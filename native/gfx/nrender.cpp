// Native renderer, Vulkan side. See nrender.h.
//
// Model: each submission's draws are recorded into their own command buffer and submitted
// without waiting; the CPU runs at most `frames_in_flight` frames ahead of the GPU. Every
// image stays in VK_IMAGE_LAYOUT_GENERAL; a full memory barrier sits between render passes
// and at the start of each command buffer. Transient data the draws read from guest memory
// (vertices, indices, constants, texture uploads) is copied into a host-visible circular
// ring while recording; space is reused once the submissions that read it have completed.
// Textures are detiled and uploaded once per distinct T# (and dropped when unused for a
// while); render targets are our own images keyed by (address, format, size), and a T# that
// points at one samples it directly. Device memory for images is suballocated from large
// blocks. Flips blit the video-out target into the window's swapchain.
#include <zstd.h>
#include "nrender.h"
#include "gcn.h"
#include "native_memory_policy.h"
#include "native_staging_pages.h"
#include "native_resource_identity.h"
#include "native_descriptor_slots.h"
#include "native_texture_identity.h"
#include "native_mip_source.h"
#include "native_image_lifetime.h"
#include "native_texture_leases.h"
#include "native_epoch_cohort.h"
#include "native_draw_batch.h"
#include "native_shader_slots.h"
#include "../src/native_ranges.h"
#include "../src/host_memory.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <thread>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <atomic>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include "formats.h"
#include "tiling.h"
#include "recompile.h"
#include "query_reduce.h"
#include "vk/vk.h"

namespace d1 {
void log(const char* fmt, ...);
}

namespace d1::ng {
std::atomic<uint64_t> g_queue_lock_wait_ns{0}, g_dma_bytes{0};  // (statistics: slow-frame report)
using namespace d1::vk;

namespace {

// 8 bytes at a time (descriptors and keys are hashed for every draw)
// (h * K1 + v, not h ^ v: with h ^ v, two keys collide whenever their first two values XOR to
// the same thing - (address, size) pairs of vertex ranges, (vs, ps) shader pairs - and a cache
// then hands back another buffer's geometry or another draw's pipeline)
inline uint64_t mix(uint64_t h, uint64_t v) {
    h = (h * 0xC2B2AE3D27D4EB4Full + v) * 0x9E3779B97F4A7C15ull;
    return h ^ (h >> 31);
}
uint64_t hash_bytes(const void* p, size_t n, uint64_t h = 0xcbf29ce484222325ull) {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        uint64_t v;
        std::memcpy(&v, b + i, 8);
        h = mix(h, v);
    }
    if (i < n) {
        uint64_t v = 0;
        std::memcpy(&v, b + i, n - i);
        h = mix(h, v ^ (uint64_t(n) << 56));
    }
    return h;
}
inline uint64_t now_ns() {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count());
}

// ---------------------------------------------------------------------------- Gnm shaders
struct GnmShader {
    const uint8_t* code = nullptr;
    uint32_t code_size = 0;
    std::vector<gcn::UsageSlot> slots;
    uint32_t user_sgprs = 0, ps_input_addr = 0;
    const uint8_t* fetch = nullptr;
    uint32_t fetch_size = 0;
    std::vector<uint16_t> semantics;  // VS: export semantics; PS: input semantics
};

uint32_t rd32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

// The game's parameter semantics are 15..22 (every vertex and pixel shader in the packages, measured):
// a shader whose semantics are all among them passes parameters at location semantic - 15, so a pixel
// shader is translated without knowing its vertex shader (see translate.h export_location).
constexpr uint32_t kSemanticBase = 15, kSemanticCount = 8;
bool fixed_semantics(const GnmShader& g);

// vs: engine vertex shader object (fetch shader size, fetch address, Gnm VsShader at +0x14)
GnmShader parse_shader(const uint8_t* obj, bool vs) {
    GnmShader s;
    const uint8_t* g = obj + (vs ? 0x14 : 0);
    const uint32_t common = rd32(g), nslots = common >> 24;
    const uint32_t regs = vs ? 0x1C : 0x30;
    s.code_size = common & 0x7FFFFF;
    s.code = reinterpret_cast<const uint8_t*>((uint64_t(rd32(g + 8)) << 8) | (uint64_t(rd32(g + 12)) << 40));
    s.user_sgprs = (rd32(g + 8 + 12) >> 1) & 0x1F;
    if (!vs) s.ps_input_addr = rd32(g + 8 + 0x1C);
    const uint8_t* counts = g + 8 + regs;
    const uint8_t* p = counts + 4;
    for (uint32_t k = 0; k < nslots; ++k, p += 4) s.slots.push_back({p[0], p[1], p[2], p[3]});
    if (vs) {
        p += 4u * counts[0];  // input semantics
        for (uint32_t k = 0; k < counts[1]; ++k, p += 2) s.semantics.push_back(uint16_t(p[0] | p[1] << 8));
        s.fetch_size = rd32(obj) & 0x7FFFFF;
        uint64_t f;
        std::memcpy(&f, obj + 8, 8);
        s.fetch = reinterpret_cast<const uint8_t*>(f);
        if (!s.fetch_size) s.fetch = nullptr;
        // The size field counts whole allocation units: past the fetch shader's last instruction
        // (s_setpc_b64 back to the vertex shader) is padding the engine never wrote, which differs
        // from run to run. The fetch shader is its instructions only (also what the shader cache hashes).
        if (s.fetch) {
            const gcn::Program fp = gcn::decode(s.fetch, s.fetch_size);
            if (fp.ended && !fp.insts.empty()) s.fetch_size = fp.insts.back().pc + fp.insts.back().size;
        }
    } else {
        for (uint32_t k = 0; k < counts[0]; ++k, p += 2) s.semantics.push_back(uint16_t(p[0] | p[1] << 8));
    }
    return s;
}

bool fixed_semantics(const GnmShader& g) {
    for (uint16_t e : g.semantics)
        if ((e & 0xFF) < kSemanticBase || (e & 0xFF) >= kSemanticBase + kSemanticCount) return false;
    return true;
}

// ---------------------------------------------------------------------------- formats
VkFormat vertex_format(uint32_t d, uint32_t n) {
    struct F { VkFormat un, sn, us, ss, ui, si, fl; };
    static const F t[15] = {
        {},
        {VK_FORMAT_R8_UNORM, VK_FORMAT_R8_SNORM, VK_FORMAT_R8_USCALED, VK_FORMAT_R8_SSCALED, VK_FORMAT_R8_UINT, VK_FORMAT_R8_SINT, {}},
        {VK_FORMAT_R16_UNORM, VK_FORMAT_R16_SNORM, VK_FORMAT_R16_USCALED, VK_FORMAT_R16_SSCALED, VK_FORMAT_R16_UINT, VK_FORMAT_R16_SINT, VK_FORMAT_R16_SFLOAT},
        {VK_FORMAT_R8G8_UNORM, VK_FORMAT_R8G8_SNORM, VK_FORMAT_R8G8_USCALED, VK_FORMAT_R8G8_SSCALED, VK_FORMAT_R8G8_UINT, VK_FORMAT_R8G8_SINT, {}},
        {{}, {}, {}, {}, VK_FORMAT_R32_UINT, VK_FORMAT_R32_SINT, VK_FORMAT_R32_SFLOAT},
        {VK_FORMAT_R16G16_UNORM, VK_FORMAT_R16G16_SNORM, VK_FORMAT_R16G16_USCALED, VK_FORMAT_R16G16_SSCALED, VK_FORMAT_R16G16_UINT, VK_FORMAT_R16G16_SINT, VK_FORMAT_R16G16_SFLOAT},
        {{}, {}, {}, {}, {}, {}, VK_FORMAT_B10G11R11_UFLOAT_PACK32},
        {{}, {}, {}, {}, {}, {}, VK_FORMAT_B10G11R11_UFLOAT_PACK32},
        {VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_FORMAT_A2B10G10R10_SNORM_PACK32, VK_FORMAT_A2B10G10R10_USCALED_PACK32, VK_FORMAT_A2B10G10R10_SSCALED_PACK32, VK_FORMAT_A2B10G10R10_UINT_PACK32, VK_FORMAT_A2B10G10R10_SINT_PACK32, {}},
        {VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_FORMAT_A2B10G10R10_SNORM_PACK32, VK_FORMAT_A2B10G10R10_USCALED_PACK32, VK_FORMAT_A2B10G10R10_SSCALED_PACK32, VK_FORMAT_A2B10G10R10_UINT_PACK32, VK_FORMAT_A2B10G10R10_SINT_PACK32, {}},
        {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_SNORM, VK_FORMAT_R8G8B8A8_USCALED, VK_FORMAT_R8G8B8A8_SSCALED, VK_FORMAT_R8G8B8A8_UINT, VK_FORMAT_R8G8B8A8_SINT, {}},
        {{}, {}, {}, {}, VK_FORMAT_R32G32_UINT, VK_FORMAT_R32G32_SINT, VK_FORMAT_R32G32_SFLOAT},
        {VK_FORMAT_R16G16B16A16_UNORM, VK_FORMAT_R16G16B16A16_SNORM, VK_FORMAT_R16G16B16A16_USCALED, VK_FORMAT_R16G16B16A16_SSCALED, VK_FORMAT_R16G16B16A16_UINT, VK_FORMAT_R16G16B16A16_SINT, VK_FORMAT_R16G16B16A16_SFLOAT},
        {{}, {}, {}, {}, VK_FORMAT_R32G32B32_UINT, VK_FORMAT_R32G32B32_SINT, VK_FORMAT_R32G32B32_SFLOAT},
        {{}, {}, {}, {}, VK_FORMAT_R32G32B32A32_UINT, VK_FORMAT_R32G32B32A32_SINT, VK_FORMAT_R32G32B32A32_SFLOAT},
    };
    if (d == 0 || d > 14) return VK_FORMAT_UNDEFINED;
    const F& f = t[d];
    switch (n) {
    case 0: return f.un;
    case 1: return f.sn;
    case 2: return f.us;
    case 3: return f.ss;
    case 4: return f.ui;
    case 5: return f.si;
    case 7: return f.fl;
    default: return VK_FORMAT_UNDEFINED;
    }
}

bool is_sint_format(VkFormat f) {
    switch (f) {
    case VK_FORMAT_R8_SINT: case VK_FORMAT_R16_SINT: case VK_FORMAT_R32_SINT: case VK_FORMAT_R8G8_SINT:
    case VK_FORMAT_R16G16_SINT: case VK_FORMAT_R32G32_SINT: case VK_FORMAT_R8G8B8A8_SINT:
    case VK_FORMAT_R16G16B16A16_SINT: case VK_FORMAT_R32G32B32A32_SINT: case VK_FORMAT_A2B10G10R10_SINT_PACK32:
        return true;
    default:
        return false;
    }
}

bool is_int_format(VkFormat f) {
    switch (f) {
    case VK_FORMAT_R8_UINT: case VK_FORMAT_R8_SINT: case VK_FORMAT_R16_UINT: case VK_FORMAT_R16_SINT:
    case VK_FORMAT_R32_UINT: case VK_FORMAT_R32_SINT: case VK_FORMAT_R8G8_UINT: case VK_FORMAT_R8G8_SINT:
    case VK_FORMAT_R16G16_UINT: case VK_FORMAT_R16G16_SINT: case VK_FORMAT_R32G32_UINT: case VK_FORMAT_R32G32_SINT:
    case VK_FORMAT_R8G8B8A8_UINT: case VK_FORMAT_R8G8B8A8_SINT: case VK_FORMAT_R16G16B16A16_UINT:
    case VK_FORMAT_R16G16B16A16_SINT: case VK_FORMAT_R32G32B32A32_UINT: case VK_FORMAT_R32G32B32A32_SINT:
    case VK_FORMAT_A2B10G10R10_UINT_PACK32:
        return true;
    default:
        return false;
    }
}

// CB_COLOR_INFO NUMBER_TYPE -> image NUM_FORMAT numbering
uint32_t cb_number_to_nfmt(uint32_t n) { return n == 6 ? 9u : n; }

VkComponentSwizzle swz(uint32_t sel) {
    switch (sel) {
    case 0: return VK_COMPONENT_SWIZZLE_ZERO;
    case 1: return VK_COMPONENT_SWIZZLE_ONE;
    case 4: return VK_COMPONENT_SWIZZLE_R;
    case 5: return VK_COMPONENT_SWIZZLE_G;
    case 6: return VK_COMPONENT_SWIZZLE_B;
    case 7: return VK_COMPONENT_SWIZZLE_A;
    default: return VK_COMPONENT_SWIZZLE_ZERO;
    }
}

gcn::TexDim tex_dim(uint32_t type) {
    switch (type) {
    case 10: return gcn::TexDim::Tex3D;
    case 11: return gcn::TexDim::Cube;
    case 12: case 13: return gcn::TexDim::Tex2DArray;
    default: return gcn::TexDim::Tex2D;
    }
}
VkImageViewType view_type(gcn::TexDim d) {
    switch (d) {
    case gcn::TexDim::Tex3D: return VK_IMAGE_VIEW_TYPE_3D;
    case gcn::TexDim::Cube: return VK_IMAGE_VIEW_TYPE_CUBE;
    case gcn::TexDim::Tex2DArray: return VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    default: return VK_IMAGE_VIEW_TYPE_2D;
    }
}

VkBlendFactor blend_factor(uint32_t f) {
    switch (f) {
    case 0: return VK_BLEND_FACTOR_ZERO;
    case 1: return VK_BLEND_FACTOR_ONE;
    case 2: return VK_BLEND_FACTOR_SRC_COLOR;
    case 3: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case 4: return VK_BLEND_FACTOR_SRC_ALPHA;
    case 5: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case 6: return VK_BLEND_FACTOR_DST_ALPHA;
    case 7: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case 8: return VK_BLEND_FACTOR_DST_COLOR;
    case 9: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case 10: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    case 13: return VK_BLEND_FACTOR_CONSTANT_COLOR;
    case 14: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
    // dual-source factors: the translated shaders have no second output (and the device may not
    // enable dualSrcBlend): undefined in Vulkan, so the first output stands in
    case 15: return VK_BLEND_FACTOR_SRC_COLOR;
    case 16: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case 17: return VK_BLEND_FACTOR_SRC_ALPHA;
    case 18: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case 19: return VK_BLEND_FACTOR_CONSTANT_ALPHA;
    case 20: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
    default: return VK_BLEND_FACTOR_ONE;
    }
}
VkBlendOp blend_op(uint32_t f) {
    switch (f) {
    case 1: return VK_BLEND_OP_SUBTRACT;
    case 2: return VK_BLEND_OP_MIN;
    case 3: return VK_BLEND_OP_MAX;
    case 4: return VK_BLEND_OP_REVERSE_SUBTRACT;
    default: return VK_BLEND_OP_ADD;
    }
}
VkStencilOp stencil_op(uint32_t o) {
    switch (o) {
    case 1: return VK_STENCIL_OP_ZERO;
    // 2 ONES, 3 REPLACE_TEST, 4 REPLACE_OP: a replace with the value set per draw (stencil_dynamic)
    case 2: case 3: case 4: return VK_STENCIL_OP_REPLACE;
    case 5: return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
    case 6: return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
    case 7: return VK_STENCIL_OP_INVERT;
    case 8: return VK_STENCIL_OP_INCREMENT_AND_WRAP;
    case 9: return VK_STENCIL_OP_DECREMENT_AND_WRAP;
    // AND / OR with STENCILOPVAL: replace with 0 / 0xFF through a write mask of the bits
    // concerned; XOR: invert those bits (stencil_dynamic)
    case 10: case 11: return VK_STENCIL_OP_REPLACE;
    case 12: return VK_STENCIL_OP_INVERT;
    default: return VK_STENCIL_OP_KEEP;
    }
}
// Reference and write mask for a draw's stencil ops (DB_STENCILREFMASK: test value, test mask,
// write mask, op value). Vulkan has one reference for the test and REPLACE, and no
// AND/OR/XOR: the op that writes (z-pass, else z-fail, else fail) picks the value and mask.
void stencil_dynamic(const RenderState& rs, uint32_t refmask, uint32_t& ref, uint32_t& write_mask) {
    ref = refmask & 0xFF, write_mask = refmask >> 16 & 0xFF;
    const uint32_t opval = refmask >> 24 & 0xFF;
    int value = -1;
    switch (rs.stencil_op) {
    case 2: value = 0xFF; break;
    case 4: value = int(opval); break;
    case 10: value = 0, write_mask &= ~opval & 0xFF; break;
    case 11: value = 0xFF, write_mask &= opval; break;
    case 12: write_mask &= opval; break;
    default: break;
    }
    if (value >= 0 && rs.stencil_ref_from_op) ref = uint32_t(value);
}

}  // namespace

// ---------------------------------------------------------------------------- render states
// Interned once per distinct state: a table that only grows (ids index it without a lock) and a
// map from the engine words, behind a shared mutex; each thread remembers its last few answers.
namespace {
constexpr uint32_t kMaxRenderStates = 1u << 14;
RenderState* const g_states = new RenderState[kMaxRenderStates];  // (heap: not 600 KB of initialised image data)
std::atomic<uint32_t> g_state_count{0};
std::shared_mutex g_states_m;
std::unordered_map<uint64_t, uint32_t> g_state_by_value;  // (hash of the RenderState)
std::unordered_map<uint64_t, uint32_t> g_state_by_words;  // (hash of the engine words)

RenderState convert_state(uint8_t prim, uint32_t su_sc_mode, uint32_t blend, uint32_t target_mask, uint32_t depth_ctl,
                          uint32_t stencil_ctl) {
    RenderState r{};
    r.prim = prim;
    r.cull = uint8_t((su_sc_mode & 1 ? VK_CULL_MODE_FRONT_BIT : 0) | (su_sc_mode & 2 ? VK_CULL_MODE_BACK_BIT : 0));
    r.front_face = uint8_t((su_sc_mode & 4) ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE);
    r.depth_bias = (su_sc_mode >> 11 & 3) != 0;
    r.depth_test = depth_ctl >> 1 & 1;
    r.depth_write = depth_ctl >> 2 & 1;
    r.depth_compare = uint8_t(depth_ctl >> 4 & 7);
    r.stencil_test = depth_ctl & 1;
    auto face = [](uint32_t func, uint32_t ops) {
        return RenderState::Face{uint8_t(stencil_op(ops & 0xF)), uint8_t(stencil_op(ops >> 4 & 0xF)),
                                 uint8_t(stencil_op(ops >> 8 & 0xF)), uint8_t(func & 7)};
    };
    r.front = face(depth_ctl >> 8, stencil_ctl);
    r.back = (depth_ctl >> 7 & 1) ? face(depth_ctl >> 20, stencil_ctl >> 12) : r.front;
    uint32_t op = stencil_ctl >> 4 & 0xF;
    if (!op) op = stencil_ctl >> 8 & 0xF;
    if (!op) op = stencil_ctl & 0xF;
    r.stencil_op = uint8_t(op);
    const uint32_t func = depth_ctl >> 8 & 7;
    r.stencil_ref_from_op = func == 0 || func == 7 || !(depth_ctl & 1);
    r.stencil_writes = (stencil_ctl & 0xFFFFFF) != 0;
    if (blend >> 30 & 1) {
        r.blend = 1;
        r.color_src = uint8_t(blend_factor(blend & 0x1F));
        r.color_op = uint8_t(blend_op(blend >> 5 & 7));
        r.color_dst = uint8_t(blend_factor(blend >> 8 & 0x1F));
        if (blend >> 29 & 1) {
            r.alpha_src = uint8_t(blend_factor(blend >> 16 & 0x1F));
            r.alpha_op = uint8_t(blend_op(blend >> 21 & 7));
            r.alpha_dst = uint8_t(blend_factor(blend >> 24 & 0x1F));
        } else {
            r.alpha_src = r.color_src, r.alpha_op = r.color_op, r.alpha_dst = r.color_dst;
        }
    }
    r.write_mask = target_mask;
    return r;
}

uint32_t intern_state(const RenderState& r, uint64_t words_key, bool by_words) {
    const uint64_t vk = hash_bytes(&r, sizeof r);
    std::unique_lock lk(g_states_m);
    uint32_t id;
    if (auto it = g_state_by_value.find(vk); it != g_state_by_value.end() &&
        std::memcmp(&g_states[it->second], &r, sizeof r) == 0)
        id = it->second;
    else {
        id = g_state_count.load(std::memory_order_relaxed);
        if (id >= kMaxRenderStates) return 0;  // (never reached: the game has a few hundred)
        g_states[id] = r;
        g_state_count.store(id + 1, std::memory_order_release);
        g_state_by_value[vk] = id;
    }
    if (by_words) g_state_by_words[words_key] = id;
    return id;
}
}  // namespace

uint32_t render_state(uint8_t prim, uint32_t su_sc_mode, uint32_t blend, uint32_t target_mask, uint32_t depth_ctl,
                      uint32_t stencil_ctl) {
    const uint64_t words[3] = {uint64_t(prim) << 32 | su_sc_mode, uint64_t(blend) << 32 | target_mask,
                               uint64_t(depth_ctl) << 32 | stencil_ctl};
    struct Last { uint64_t w[3]; uint32_t id; bool valid; };
    static thread_local Last last[16]{};
    const uint64_t key = hash_bytes(words, sizeof words);
    Last& l = last[key & 15];
    if (l.valid && std::memcmp(l.w, words, sizeof words) == 0) return l.id;
    uint32_t id;
    bool found = false;
    {
        std::shared_lock lk(g_states_m);
        if (auto it = g_state_by_words.find(key); it != g_state_by_words.end()) id = it->second, found = true;
    }
    // (a words hash collision would only cost a wrong cached id; the value check below decides)
    const RenderState r = convert_state(prim, su_sc_mode, blend, target_mask, depth_ctl, stencil_ctl);
    if (!found || std::memcmp(&g_states[id], &r, sizeof r) != 0) id = intern_state(r, key, true);
    std::memcpy(l.w, words, sizeof words), l.id = id, l.valid = true;
    return id;
}

uint32_t render_state(const RenderState& s) {
    {
        const uint64_t vk = hash_bytes(&s, sizeof s);
        std::shared_lock lk(g_states_m);
        if (auto it = g_state_by_value.find(vk); it != g_state_by_value.end() && std::memcmp(&g_states[it->second], &s, sizeof s) == 0)
            return it->second;
    }
    return intern_state(s, 0, false);
}

const RenderState& render_state_of(uint32_t id) { return g_states[id < g_state_count.load(std::memory_order_acquire) ? id : 0]; }

namespace {

VkSamplerAddressMode address_mode(uint32_t c) {
    switch (c) {
    case 0: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    case 1: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    case 2: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    case 3: case 5: case 7: return VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE;
    default: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    }
}

// ---------------------------------------------------------------------------- resources
// device memory suballocation (see Heap)
struct Alloc {
    VkDeviceMemory mem = VK_NULL_HANDLE;
    uint64_t offset = 0, size = 0;
    int block = -1;  // -1: dedicated allocation
};

struct ViewHandle {
    VkImageView view = VK_NULL_HANDLE;
    uint16_t id = 0;
    uint8_t dim = 0;        // gcn::TexDim (0..3)
    uint8_t kind = 0;       // 0 = float, 1 = uint, 2 = sint
    bool filterable = true;
};

struct Image {
    ImageLifetime<Image> lifetime;
    VkImage image = VK_NULL_HANDLE;
    Alloc mem;
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint32_t w = 1, h = 1, d = 1, layers = 1, levels = 1;
    bool depth = false, stencil = false, cube = false, is3d = false;
    uint32_t swap = 0;  // render target COMP_SWAP
    uint64_t base = 0;
    VkImageView attachment = VK_NULL_HANDLE;
    VkImageAspectFlags att_aspect = 0;  // attachment view made when first rendered to (0: none)
    std::unordered_map<uint64_t, ViewHandle> views;
    std::unordered_map<uint64_t, VkImageView> slice_attachments;
    bool bound = false;  // (a pass has rendered to it: a target made ahead for an engine record is not, at first)
    std::atomic<uint64_t> last_used{0};  // (latest submission that used it; recording threads raise it: touch_image)
    uint32_t bind_slice = 0;  // layered target: the slice the current pass renders
    uint64_t src_addr = 0, src_size = 0, version = ~0ull, checked = 0;
    uint32_t torn = 0;
    uint32_t tile_mode = 0, pitch = 0, bpp = 0;
    uint64_t tv_version = ~0ull, tv_size = 0, tv_frame = 0;
    std::atomic<uint64_t> last_frame{0};  // st.frames when last used (frame-based eviction horizon)
    uint64_t content = 0;
    bool overlaps_source(uint64_t a, uint64_t e) const {
        return src_size && a < src_addr + src_size && e > src_addr;
    }
    std::atomic<bool> stale{false};  // (contents rewritten since the copy; set under the lock, read by recording threads)
    // Copied by the engine function that writes it, at the write (texture_written): current without
    // watching or comparing its memory.
    bool written_at_source = false;
};

struct Shader {
    VkShaderModule module = VK_NULL_HANDLE;
    VkShaderModule rect_gs = VK_NULL_HANDLE;
    gcn::Result res;
    bool ok = false;
    uint64_t key = 0;  // its key in Renderer::shaders
};

struct Pipeline {
    // Built on a compile thread (pipeline_resolve queues it): draws use it once `ready` is set.
    enum : uint8_t { Pending, Ready, Failed };
    std::atomic<uint8_t> status{Pending};
    // the fast-linked pipeline, replaced by the link-time-optimised one once that is built (both stay alive)
    std::atomic<VkPipeline> pipeline{VK_NULL_HANDLE};
    bool ready() const { return status.load(std::memory_order_acquire) == Ready; }
    // Whoever claims a pending pipeline builds it: a compile thread (warm-up, ahead of the draws) or the
    // draw that needs it now, which never waits for the queue. `job` is the create call (Renderer::PipelineJob).
    std::atomic<bool> claimed{false};
    std::shared_ptr<void> job;
    Shader* vs = nullptr;
    Shader* ps = nullptr;
    uint16_t vertex_slots=0,instance_slots=0,range_slots=0;
};

struct SamplerEntry {
    VkSampler smp = VK_NULL_HANDLE;
    uint16_t id = 0;
};

struct Buffer {
    VkBuffer buf = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    uint8_t* map = nullptr;
    uint64_t size = 0;
    uint32_t type = UINT32_MAX;  // memory type
};

struct Stats {
    uint64_t frames = 0, submits = 0, draws = 0, clears = 0, skipped = 0, pipelines = 0, textures = 0, targets = 0,
             shaders = 0, bad_shaders = 0, ring_peak = 0, evicted = 0;
    uint64_t bytes_vtx = 0, bytes_idx = 0, bytes_cb = 0, bytes_tex = 0;  // copied into the ring
    uint64_t bytes_geo = 0, geo_hits = 0, tex_reloads = 0, tex_torn = 0, geo_torn = 0, target_writes = 0, mips_filled = 0, tex_inplace = 0;                 // geometry cache uploads
    // CPU time per phase (ns): targets+textures pre-pass, then per draw: targets+pipeline,
    // geometry, descriptors, commands; frames counted for averages
    uint64_t geo_stale = 0, predicated = 0, zpass_dumps = 0, t_bind = 0, t_view = 0, t_vkimg = 0, t_heap = 0, heap_scans = 0, heap_blocks_new = 0, t_detile = 0, t_fill = 0, t_watch = 0, t_mkimg = 0, t_tgt = 0, t_tex_hit = 0, t_tex_load = 0, tex_checks = 0, tex_unwatched = 0, t_pre = 0, t_pipe = 0, t_geo = 0, t_desc = 0, t_cmd = 0, t_idx = 0, t_pbeg = 0, t_vbind = 0, t_state = 0, t_frames = 0, t_draws = 0, memo_hits = 0, memo_misses = 0, memo_gen = 0;
    uint64_t t_wait = 0, t_submit = 0;  // waiting for the GPU (fences), vkQueueSubmit2
    // CPU time (ns) spent translating shaders and building pipelines, on whatever thread did it
    std::atomic<uint64_t> t_translate{0}, t_pipeline_build{0};
    std::atomic<uint64_t> waiting_pipeline{0};  // pipelines a draw built itself (not yet built by a compile thread)
    uint64_t t_acquire = 0, t_present_call = 0, t_frame_end = 0, t_cache_save = 0;
    uint64_t max_acquire = 0, max_present_call = 0, max_frame_end = 0, max_cache_save = 0;
    double gpu_span_ns = 0, gpu_span_max_ns = 0;
    uint64_t gpu_span_count = 0;
    // engine resources: uses with an unchanged epoch, moves with the same contents, real changes
    uint64_t res_hits = 0, res_moves = 0, res_changed = 0, geo_res_hits = 0, geo_res_moves = 0, geo_res_changed = 0;
    uint64_t res_verify_ok = 0, res_verify_missed = 0;
    // (census) memory still write-tracked: textures by key -> bytes, geometry lookups
    std::unordered_map<uint64_t, uint64_t> unreg_tex;
    uint64_t why_ib_range = 0;  // indexed draws whose range is outside their engine index buffer
    uint64_t geo_unowned = 0;  // draws whose vertices or indices are in memory that is no engine resource (BLOCKER)
    std::unordered_map<std::string, uint64_t> skip;
};

// Device-local memory for images: 256 MiB blocks per memory type, first fit with a free
// list per block (drivers limit the number of allocations; Windows drivers often to 4096).
struct Heap {
    struct Block {
        VkDeviceMemory mem = VK_NULL_HANDLE;
        uint32_t type = 0;
        uint64_t size = 0;
        std::map<uint64_t, uint64_t> free;           // offset -> size
        std::multimap<uint64_t, uint64_t> by_size;  // size -> offset (the same ranges, for best fit)
        void add(uint64_t off, uint64_t size) {
            free[off] = size;
            by_size.emplace(size, off);
        }
        void remove(uint64_t off, uint64_t size) {
            free.erase(off);
            for (auto [i, e] = by_size.equal_range(size); i != e; ++i)
                if (i->second == off) {
                    by_size.erase(i);
                    break;
                }
        }
    };
    std::vector<Block> blocks;
    uint64_t used = 0, reserved = 0;
};

// One submitted (or recording) command buffer and what must outlive it.
struct Sub {
    VkCommandPool cpool = VK_NULL_HANDLE;  // its own (lists are recorded on several threads at once)
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    VkFence completion_fence = VK_NULL_HANDLE; // shared with the last slot in a submitted group
    uint64_t serial = 0;
    enum State : uint8_t { Idle, Recording, Recorded, Inflight } state = Idle;
    uint64_t submit_no = 0;   // the first recording that used it (what it may reference)
    uint64_t ring_begin = 0;  // ring position (absolute) when recording started
    std::vector<Buffer> staging;
    std::vector<Buffer> geo_staging;
    uint64_t geo_staging_used = 0, geo_staging_committed = 0;
    std::vector<uint64_t> lt_refs;  // (D1_NG_CHECK_LIFETIME) geometry allocations its draws bind: block << 40 | offset
    std::vector<VkDescriptorPool> pools;            // descriptor sets of this submission's draws
    size_t pool = 0;                                // the pool being allocated from
    // secondary command buffers recorded by the worker threads (one pool per worker)
    struct Secondaries { VkCommandPool pool = VK_NULL_HANDLE; std::vector<VkCommandBuffer> cbs; size_t used = 0; };
    std::vector<Secondaries> sec;
    // occlusion counting (ZPASS_DONE dumps): one query per stretch of draws between two dumps
    // (and render pass boundaries); a dump's counter is the sum of the stretches before it
    VkQueryPool qpool = VK_NULL_HANDLE;
    VkQueryPool timepool = VK_NULL_HANDLE;
    // D1_NG_GPU_TIMING: a timestamp before and after each render pass instance, and what the pass was
    VkQueryPool passpool = VK_NULL_HANDLE;
    struct PassMeta { uint32_t w = 0, h = 0, ncolor = 0, draws = 0, branchy = 0; VkFormat f0 = VK_FORMAT_UNDEFINED; bool depth = false, ended = false; };
    std::vector<PassMeta> passes;
    uint32_t q_used = 0;
    struct ZRec { uint64_t dest; uint32_t boundary; uint64_t mapping; };
    std::vector<ZRec> zrecs;
    // dynamic textures (CPU-written memory, no resource) the list samples: their T# and the
    // hash of the memory when copied; checked again at submission (the CPU may still write
    // them between the list's end and its submission - the console reads them even later)
    struct DynUse { uint32_t t[8]; uint64_t hash; };
    std::vector<DynUse> dyn;
};

struct GeoBlock {
    Buffer buf;
    bool device_local = false; // unmapped GPU-owned geometry pool, written by transfer commands
    std::map<uint64_t, uint64_t> free;  // offset -> size
};

// Window presentation.
struct Swapchain {
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkSwapchainKHR chain = VK_NULL_HANDLE;
    VkSurfaceFormatKHR format{};
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    VkExtent2D extent{};
    std::vector<VkImage> images;
    std::vector<VkSemaphore> acquired;  // per frame slot
    std::vector<uint64_t> acquire_serial; // last submission consuming each acquire semaphore
    std::vector<VkSemaphore> ready;     // per swapchain image
    uint32_t slot = 0;
    bool failed = false;     // no surface / no swapchain support: stop trying
    bool stale = false;      // out of date or resized: rebuild before the next acquire
    uint32_t want_w = 0, want_h = 0;
    std::unique_ptr<Image> raw;  // UNORM copy of an sRGB video-out image (blit without decoding)
    uint64_t presented = 0;
};

// Raise an image's last use (several recording threads may touch it; never lowered).
inline void touch_image(Image* img, uint64_t submit, uint64_t frame) {
    for (uint64_t v = img->last_used.load(std::memory_order_relaxed); v < submit && !img->last_used.compare_exchange_weak(v, submit, std::memory_order_relaxed);) {}
    for (uint64_t v = img->last_frame.load(std::memory_order_relaxed); v < frame && !img->last_frame.compare_exchange_weak(v, frame, std::memory_order_relaxed);) {}
}

struct Renderer {
    Options opt;
    Context ctx;
    std::mutex m;
    VkCommandPool pool = VK_NULL_HANDLE;
    Buffer ring;
    // The game's constant memory: the device contexts' command-buffer arena, where the engine writes
    // constants. As on the console the GPU reads it where it is: the arena is imported as Vulkan memory
    // (VK_EXT_external_memory_host, coherent) and a draw's constant buffers are uniform-buffer ranges of
    // it. The engine writes them until the list runs; its chunks are reused only once the GPU is done.
    uint64_t cmem_base = 0, cmem_size = 0;
    VkBuffer cmem_buf = VK_NULL_HANDLE;
    VkDeviceMemory cmem_mem = VK_NULL_HANDLE;
    uint64_t cmem_misaligned = 0;  // constant buffers bound off the uniform-buffer alignment (draws skipped)
    // The uniform-buffer alignment constants are allocated and bound with: the GPU's, or a larger power of
    // two from D1_NG_CB_ALIGN (to check, on a GPU with a small one, that the game binds only what it
    // allocated: every GPU then draws the same).
    uint32_t cb_alignment() const {
        static const uint32_t forced = [] { const char* v = std::getenv("D1_NG_CB_ALIGN"); return v ? uint32_t(std::atoi(v)) : 0u; }();
        const uint32_t dev = uint32_t(std::max<uint64_t>(16, ctx.props.limits.minUniformBufferOffsetAlignment));
        return forced > dev && (forced & (forced - 1)) == 0 ? forced : dev;
    }
    std::atomic<uint64_t> cb_align_n[4] = {};  // constant buffers bound: 256-, 64-, 16-byte aligned, other
    uint64_t cmem_outside = 0;  // constant buffers bound outside it (draws skipped)
    std::atomic<uint64_t> records_floor{0};  // min_live_submit() when last computed
    uint64_t constant_memory(void* base, uint64_t size);
    void publish_records_floor();
    uint64_t ring_head = 0;                 // absolute position of the next ring allocation
    std::vector<Sub> subs;
    std::deque<uint32_t> inflight;          // submitted, in order
    std::vector<uint32_t> idle_subs;
    uint64_t serial_next = 1, serial_done = 0;
    std::atomic<uint64_t> serial_done_seen{0};  // serial_done, readable without the lock
    std::deque<uint64_t> frame_ends;        // last submission serial of each recent frame
    Heap heap;
    Swapchain sc;
    VkPipelineCache pcache = VK_NULL_HANDLE;
    std::vector<GeoBlock> geo_blocks;  // (reserved up front: never reallocated, read without a lock)
    // geometry blocks (the engine buffers' native allocations), their free lists and geo_bytes under geo_block_m
    std::atomic<uint64_t> geometry_owned_range_reads{0},geometry_current_range_reads{0},geometry_range_rejects{0};
    std::mutex geo_block_m;
    uint64_t geo_bytes = 0;
    bool geo_alloc(uint64_t size, int& block, uint64_t& off, bool device_local = false);
    Buffer* geometry_staging(uint64_t bytes, StagingSpan& span);
    void geo_free_now(int block, uint64_t off, uint64_t size);
    void geo_free_later(int block, uint64_t off, uint64_t size);
    bool read_geometry_range(const Draw::Res& res,uint64_t address,uint64_t size,void* out);
    uint64_t pcache_saved_pipelines = 0;
    std::atomic<bool> pcache_writing{false};
    uint64_t pcache_saved_precompiled = 0;
    uint64_t pcache_last_attempt_ns = 0;
    void save_pipeline_cache();
    std::unordered_map<uint64_t, std::unique_ptr<Image>> targets;   // (base, format, size)
    std::unordered_map<uint64_t, Image*> target_by_base;            // newest target at an address
    std::vector<std::unique_ptr<Image>> retired;                    // replaced targets (still referenced)
    std::unordered_map<TextureKey, std::unique_ptr<Image>, TextureKeyHash> textures;
    std::unordered_map<uint64_t, SamplerEntry> samplers;
    std::shared_mutex samplers_mu;  // (read by every recording thread; written when a new sampler is made)
    std::unordered_map<uint64_t, std::unique_ptr<Shader>> shaders;
    std::unordered_map<uint64_t, std::unique_ptr<Pipeline>> pipelines;
    std::unique_ptr<Image> dummy[4][3];  // per (TexDim, tex_kind)
    VkImageView dummy_views[gcn::kBindlessImageBindings] = {};
    VkSampler dummy_sampler = VK_NULL_HANDLE;
    VkDescriptorPool bindless_pool = VK_NULL_HANDLE;
    VkDescriptorSetLayout bindless_layout = VK_NULL_HANDLE;
    VkDescriptorSetLayout cb_layout = VK_NULL_HANDLE;  // set 1: the constant buffers, pushed per draw
    Buffer cb_zero;                                  // (what an unbound constant buffer reads)
    VkDescriptorSet bindless_set = VK_NULL_HANDLE;
    VkPipelineLayout pipe_layout = VK_NULL_HANDLE;
    std::mutex bindless_m;
    DescriptorSlots<gcn::kBindlessImageBindings,gcn::kMaxBindlessViews> view_slots;
    uint16_t next_sampler_id = 1;
    uint32_t samplers_anisotropic = 0;  // [samplers_mu]
    uint64_t view_exhausted=0,sampler_exhausted=0,view_create_failed=0,sampler_create_failed=0;
    uint16_t alloc_bindless_view(VkImageView v, uint8_t dim, uint8_t kind);
    void free_bindless_view(uint16_t id, uint8_t dim, uint8_t kind);
    Stats st;
    uint32_t timestamp_bits = 0; // zero: timing disabled or unsupported
    static constexpr uint32_t kPassTimings = 1024;  // render pass instances timed per submission
    // GPU time by kind of render pass (size, first colour format, colour count, depth), per stats interval
    struct PassTiming { double ns = 0; uint64_t passes = 0, draws = 0, branchy = 0; };
    std::mutex pass_timing_m;
    std::map<std::tuple<uint32_t, uint32_t, uint32_t, uint32_t, bool>, PassTiming> pass_timing;
    double pass_timing_total_ns = 0;

    // per-submission recording state

    bool init(const Options& o);
    Buffer make_buffer(uint64_t size, VkBufferUsageFlags usage, bool host, bool prefer_device = false);
    void free_buffer(Buffer& b);
    VkDeviceMemory alloc(VkMemoryRequirements req, VkMemoryPropertyFlags required,
                         VkMemoryPropertyFlags preferred, const void* next = nullptr, uint32_t* type = nullptr);
    Buffer make_native_buffer(uint64_t size, VkBufferUsageFlags usage, VkMemoryPropertyFlags required,
                              VkMemoryPropertyFlags preferred, bool mapped);
    Alloc heap_alloc(VkMemoryRequirements req, VkImage image, bool requires_dedicated, bool prefers_dedicated);
    void heap_free(Alloc& a);
    std::unique_ptr<Image> make_image(VkFormat f, uint32_t w, uint32_t h, uint32_t d, uint32_t layers, uint32_t levels,
                                      bool cube, bool is3d, bool depth, bool stencil);
    void destroy_image(Image* img);
    ViewHandle view(Image* img, VkImageViewType type, VkComponentMapping comp, uint32_t base_level, bool depth_aspect, bool stencil_aspect = false);
    uint64_t ring_alloc(uint64_t size, uint64_t align = 256);
    // bumped whenever a render target appears or the image bound at an address changes: what
    // T#s on render targets resolve to (pipeline memo below)
    std::atomic<uint64_t> targets_gen{1};
    uint64_t gen_why[8] = {};  // (diagnostics: which bump)
    std::vector<uint64_t> ambiguous_bases;  // sorted
    // the same, append-only, read without a lock by the recording threads' pipeline caches
    static constexpr uint32_t kAmbMax = 1024;
    uint64_t amb_arr[kAmbMax] = {};
    std::atomic<uint32_t> amb_n{0};
    void publish_ambiguous(uint64_t base) {
        const uint32_t n = amb_n.load(std::memory_order_relaxed);
        if (n < kAmbMax) amb_arr[n] = base;
        amb_n.store(n + 1, std::memory_order_release);  // (past kAmbMax: every T# counts as ambiguous)
    }
    // pipeline() key without the parts that need the shared maps; ambiguous = a T# names an
    // address whose sampled image changes kind (then only pipeline() under the lock decides)
    static uint64_t color_format_signature(Image* const* colors) {
        uint64_t sig=0;
        for(unsigned i=0;i<8;++i)
            if(colors[i])sig=mix(sig,uint64_t(colors[i]->format)<<(i*4)|(i+1));
        return sig;
    }
    static uint64_t depth_format_signature(const Image* depth) {
        return depth?(uint64_t(depth->format)|(uint64_t(depth->stencil)<<16)):0;
    }
    uint64_t pipe_key(const Draw& dr,uint64_t color_signature,uint64_t depth_signature) const;
    uint64_t pipe_key(const Draw& dr,Image* const* colors,Image* depth) const {
        return pipe_key(dr,color_format_signature(colors),depth_format_signature(depth));
    }
    // what a pipeline sees of a render target sampled as a texture: dimensionality and kind
    static uint32_t target_attrs(const Image* i) {
        if (!i) return 0;
        return 1u | uint32_t(i->is3d) << 1 | uint32_t(i->depth) << 2 |
               (i->depth ? 0u : is_int_format(i->format) ? (is_sint_format(i->format) ? 16u : 8u) : 0u);
    }
    template <class M> void set_base(M& m, uint64_t base, Image* img) {
        auto [it, added] = m.try_emplace(base, img);
        if (added || it->second != img) {
            if (added) (++targets_gen, ++gen_why[0]);
            else if (target_attrs(it->second) != target_attrs(img) &&
                     !std::binary_search(ambiguous_bases.begin(), ambiguous_bases.end(), base)) {  // (see below)
                ambiguous_bases.insert(std::upper_bound(ambiguous_bases.begin(), ambiguous_bases.end(), base), base);
                publish_ambiguous(base);
                (++targets_gen, ++gen_why[0]);
            }
            // A new address changes what T#s resolve to; switching the current target at an address
            // only changes the order-dependent answers (target_for's fallback, stencil reads).
            if (added) ++target_views_gen;
            it->second = img, bump_rebind(base);
        } else if (auto ib = images_by_base.find(base); ib != images_by_base.end() && ib->second.size() > 1) {
            // (target_for picks among same-size images at one address by format)
            bool same_size = false, other_attrs = false;
            for (Image* c : ib->second)
                if (c != img && c->w == img->w && c->h == img->h) same_size = true, other_attrs |= target_attrs(c) != target_attrs(img);
            if (same_size) bump_rebind(base);
            // an address whose sampled image alternates between kinds: pipeline() keys draws
            // that sample it by what it resolves to (instead of invalidating every pipeline)
            if (other_attrs && !std::binary_search(ambiguous_bases.begin(), ambiguous_bases.end(), base)) {
                ambiguous_bases.insert(std::upper_bound(ambiguous_bases.begin(), ambiguous_bases.end(), base), base);
                publish_ambiguous(base);
                (++targets_gen, ++gen_why[1]);
            }
        }
    }
    // Asset residency and attachment aliases are separate namespaces. Only
    // unregistered descriptors can depend on attachment-address mappings.
    std::atomic<uint64_t> views_gen{1};
    std::atomic<uint64_t> target_views_gen{1};
    // Which target is current at an address (target_for's fallback, a stencil read) changes on many
    // binds; per address (hashed), so a rebind elsewhere keeps other addresses' cached answers.
    std::atomic<uint32_t> rebind_slots[4096]{};
    static size_t rebind_slot(uint64_t base) { return size_t((base >> 8) ^ (base >> 20)) & 4095; }
    uint32_t rebind_of(uint64_t base) const { return rebind_slots[rebind_slot(base)].load(std::memory_order_acquire); }
    void bump_rebind(uint64_t base) { rebind_slots[rebind_slot(base)].fetch_add(1, std::memory_order_release); }
    // what draw() last set in the current command buffer (invalid: set everything)
    struct DrawState {
        bool valid = false;
        VkPipeline pipe = VK_NULL_HANDLE;
        uint32_t vmask = 0;
        VkBuffer vb[16]{};
        VkDeviceSize voff[16]{}, vsize[16]{};
        VkViewport vp{};
        VkRect2D sc{};
        int32_t raw_vp[4]{};
        uint32_t raw_pass_w=0,raw_pass_h=0;
        float raw_znear=0,raw_zfar=0,raw_zk=0;
        uint32_t raw_state=0,raw_stencil_ref=0;
        uint64_t dyn_key = 0;  // render state + depth/stencil presence the dynamic depth/raster state was set for
        uint32_t sref = 0, cmask = 0, wmask = 0;
        float bias[2]{};
        VkBuffer ib = VK_NULL_HANDLE;
        VkDeviceSize ioff = 0;
        VkIndexType itype = VK_INDEX_TYPE_UINT16;
        uint32_t slot_words[32]{};  // push constants: each stage's texture slots (recompile.h)
        bool stage_valid[2]{};
        uint16_t cb_valid_mask[2]{};
        Draw::Cb cb_bound[2][16]{};
    };
    // What one recording (a submission's command buffer) is in the middle of: the main
    // recorder serves the submitting thread; others record lists on the engine's threads.
    struct Recorder {
        VkCommandBuffer cmd = VK_NULL_HANDLE;  // the command buffer being recorded
        uint32_t cur = UINT32_MAX;              // its submission slot (subs)
        uint64_t submit_no = 0;                 // its submission number
        bool in_pass = false;
        bool since_barrier = true;  // (GPU work recorded since the last full barrier: a sync point with none adds nothing)
        bool outside_work = true;   // (work other than draws into attachments since the last full barrier)
        // Attachments this command buffer has rendered to since its last full barrier that no engine
        // flush has made readable yet; flushed attachments of the open pass (made readable at its end);
        // an everything-flush (gpu_flush_wait) inside the open pass, done at its end.
        std::vector<Image*> unflushed, flush_due;
        // Attachments ended passes of this command buffer wrote since its last full barrier, not yet
        // ordered before anything else: the next pass that attaches one, or a copy that reads or writes
        // it, orders it first (order_attachments); independent passes are not ordered at all.
        std::vector<Image*> att_written;
        bool full_due = false;
        // Attachments the next render pass instance only reads (its draws sample them in place: stored
        // with VK_ATTACHMENT_STORE_OP_NONE, so the instance writes nothing a sample could race with),
        // and those of the open instance.
        std::vector<Image*> ro_next, pass_ro;
        // Depth targets whose depth aspect the next / the open instance's draws sample in place while
        // they write its stencil: the depth aspect is stored with VK_ATTACHMENT_STORE_OP_NONE, the
        // stencil stored as usual.
        std::vector<Image*> ro_depth_next, pass_ro_depth;
        int32_t pass_meta = -1;  // (D1_NG_GPU_TIMING: this pass's entry in its submission's passes)
        uint64_t pass_key = 0;
        Image* pass_color[8] = {};
        Image* pass_depth = nullptr;
        uint32_t pass_w = 0, pass_h = 0;
        bool pass_secondary = false;  // the current pass's contents are secondary command buffers
        DrawState dstate;
        bool q_on = false;      // this submission dumps occlusion counters
        int32_t q_active = -1;  // the query counting now (in the current pass)
        int32_t pred_cur = -1;  // the slot predicating draws now (-1: none)
        bool pred_invert = false;
        // recording a list on an engine thread: shared state is taken under the renderer's
        // lock (m) instead of the finer locks the worker threads use while it is held
        bool lr = false;
        std::vector<Sub::DynUse> dyn;  // (see Sub::dyn)
        // attachments the current pass's draws sample: read from a copy made before the pass
        std::vector<std::pair<Image*, Image*>> snaps;  // (attachment, snapshot)
        // This run's texture slots that read one of the run's colour attachments in place at their own
        // pixel (a local read: feedback_snapshots, read by resolve_draw_resources), and the open
        // instance's input-attachment set (set 2) for them.
        struct LocalRead { const Draw* dr; uint8_t slot, j; };
        std::vector<LocalRead> local_reads;
        VkDescriptorSet ia_set = VK_NULL_HANDLE;
        // views of the snapshots for the T#s this list samples: (T# hash ^ snapshot set, view or none)
        std::vector<std::pair<uint64_t, ViewHandle>> snap_views;
        // Transfer writes not yet made available to sampling/attachments.
        std::vector<Image*> pending_uploads;
        // snapshots that still equal their attachment at this point of this command buffer (no
        // command recorded here since the copy writes it): a later pass samples them uncopied.
        // Per command buffer: lists are recorded in any order but run in submission order.
        struct Fresh { Image* img; Image* sn; uint8_t valid; };  // valid: 1 color / depth, 2 stencil
        std::vector<Fresh> fresh;
        // this render pass instance: attachments sampled in place (read-only so far: valid in
        // Vulkan as long as no command of the instance writes them) and what it has written
        std::vector<std::pair<Image*, uint8_t>> pass_live, pass_written;
        uint64_t snap_key = 0;                          // the attachments they were made for
    };
    // per attachment image, its snapshot image (feedback: a draw sampling what it renders into)
    std::unordered_map<Image*, std::unique_ptr<Image>> snap_img;
    uint64_t snap_copies = 0;
    static uint64_t pass_key_of(Image* const* colors, Image* depth) {
        uint64_t key = uint64_t(depth);
        for (int i = 0; i < 8; ++i) key = mix(mix(key, uint64_t(colors[i])), colors[i] ? colors[i]->bind_slice : 0);
        return key;
    }
    // (new_pass: the run gets a render pass instance of its own)
    bool feedback_snapshots(const Draw* const* run, size_t n, Image* const* colors, Image* depth, bool new_pass = false,
                            bool unlocked = false);
    bool local_read_run(const Draw* const* run, size_t n, Image* const* colors, Image* img);
    bool own_pixel_slot(const Draw& dr, uint32_t slot, Image* img);
    VkDescriptorSet input_attachment_set(Image* const* colors);
    VkDescriptorSetLayout ia_layout = VK_NULL_HANDLE;  // set 2: the colour attachments read in place
    // local reads (feedback_snapshots): runs whose samples of an attachment they write are reads of
    // their own pixel, and why the others are not
    uint64_t local_read_runs = 0, local_read_draws = 0, local_read_no[8] = {};
    bool sampled_target(const uint32_t* t, uintptr_t rt, bool fill, Image*& target, Image*& stencil);
    // what these draws may write: bit i color target i, bit 8 depth, bit 9 stencil
    static uint32_t run_writes(const Draw* const* run, size_t n);
    // Shared images (render targets, snapshots) are set up - layout, first clear - in the upload
    // slot when lists are recorded on engine threads: it is submitted before every list
    // recorded after this one, while lists run in the engine's submission order, not the order
    // they were recorded in (a list submitted earlier could otherwise use the image before the
    // list that made it had set it up). Outside a render pass in any case.
    struct UpSlot {
        Recorder* prev;
        bool on;
        ~UpSlot() { if (on) tr = prev; }
    };
    UpSlot to_upload_slot() {
        if (!rc().lr || tr == &up_rec) {
            if (rc().in_pass) end_pass();
            return {tr, false};
        }
        Recorder* const prev = tr;
        const uint64_t sn = rc().submit_no;
        tr = &up_rec;
        up_rec.lr = true;
        if (up_rec.cur == UINT32_MAX) up_rec.submit_no = sn, begin_record();
        if (up_rec.cur == UINT32_MAX) {
            tr = prev;
            if (rc().in_pass) end_pass();
            return {prev, false};
        }
        return {prev, true};
    }
    void wrote_target(Image* img, uint8_t aspects = 3) {
        auto& f = rc().fresh;
        for (size_t i = 0; i < f.size();)
            if (f[i].img == img && !(f[i].valid &= uint8_t(~aspects))) f[i] = f.back(), f.pop_back();
            else ++i;
    }
    void mark_target_write(Image* img,uint8_t aspects){
        if(!img||!aspects)return;
        wrote_target(img,aspects);
    }
    uint64_t snap_reused = 0, snap_failed=0;
    // snapshot copies by what the run does with the sampled attachment: writes the sampled aspect too (GCN's
    // read of memory as it was), or only samples it (depth or colour)
    uint64_t snap_written = 0, snap_ro_depth = 0, snap_ro_color = 0;
    std::atomic<uint64_t> sampled_in_place{0};  // runs' samples of an attachment they do not write, read in place (no copy)
    std::atomic<uint64_t> sampled_depth_in_place{0};  // runs' samples of a depth aspect while they write the stencil, read in place
    ViewHandle target_view(Image* img, const Image* like, const uint32_t* t);
    Recorder up_rec;  // uploads and target set-up for lists recorded on engine threads
    // the loader thread: engine shaders prepared when the engine binds them (textures and
    // buffers have their own native paths: native_texture_*, native_buffer_*)
    struct LoadJob {
        uint8_t kind; uint32_t t[8]; uint64_t base,size,res,obj; MappingSpans mapping;
    }; // 2 VS, 3 PS
    std::mutex load_m;
    std::condition_variable load_cv;
    std::deque<LoadJob> load_q;
    std::unordered_set<uint64_t> load_pending; // speculative work only; first use remains authoritative
    static uint64_t load_key(const LoadJob& j) {
        uint64_t h=mix(mix(mix(j.kind,j.res),j.obj),mix(j.base,j.size));
        for(const auto& span:j.mapping)h=mix(mix(mix(h,span.base),span.size),span.identity);
        return h;
    }
    std::thread loader;
    bool load_on = false;
    std::atomic<uint64_t> ld_tex{0}, ld_moves{0}, ld_buf{0}, ld_stale{0}, ld_skipped{0}, ld_dropped{0}, ld_ns{0};
    void start_loader();

    // Native textures (docs/native-port-plan.md, piece 1). One GPU image per engine texture
    // object (resource types 1-3), owned for as long as the engine's resource identity lasts.
    // The engine's own events drive it: a bind and every resident-mips change hand over the
    // descriptor the engine just built. The image always has the authored full mip chain; a
    // streamed texture's sharp top mip is uploaded into it when it arrives, and dropping it only
    // moves the lowest viewed mip. Nothing is keyed by, or inferred from, a memory address.
    struct NativeTexture {
        std::unique_ptr<Image> img;
        uint32_t id = 0;        // engine resource id (identity >> 32)
        uint8_t top = 0xff;     // lowest mip with valid contents; 0xff before the first upload
        bool streamed = false;  // authored with a separately streamed top mip
    };
    struct NativeTextureJob {
        uint64_t obj = 0, res = 0;
        uint32_t words[8]{};
        uint16_t full_w = 0, full_h = 0, full_d = 1;
        uint8_t full_mips = 0;
        bool streamed = false;
        std::vector<uint8_t> tiled;  // empty: the top mip was dropped, nothing to upload
    };
    std::shared_mutex ntex_mu;  // the table; taken after m when both are needed
    std::unordered_map<uint64_t, NativeTexture> ntex;  // key: engine texture object
    std::mutex ntex_qm;
    std::condition_variable ntex_cv;
    std::deque<NativeTextureJob> ntex_q;
    bool ntex_on = false;
    std::atomic<uint64_t> ntex_gen{1};  // bumped whenever any texture's image or resident mips change
    std::atomic<uint64_t> ntex_events{0}, ntex_uploads{0}, ntex_drops{0}, ntex_created{0}, ntex_retired{0},
        ntex_rejected{0}, ntex_unready{0}, ntex_unowned{0}, ntex_unowned_draws{0}, ntex_lookups{0}, ntex_misses{0}, ntex_gens{0}, ntex_bytes{0}, ntex_ns{0}, ntex_snapshot_ns{0};
    void native_texture_event(uint64_t obj, uint64_t res, bool moved);
    void native_texture_load(NativeTextureJob& j);
    void native_texture_sweep();
    bool native_texture_view(uint64_t obj, uint64_t res, const uint32_t* t, gcn::TexDim dim, ViewHandle& out);
    // Native buffers: one device-local allocation per engine vertex or index buffer object
    // (resource types 4 and 6), built from the bytes the engine hands over when it binds the
    // resource. Moves and re-points keep it: they change where the engine keeps the bytes, never
    // the bytes (measured: about 20,000 moves in Earth patrol, none with different contents).
    // A new resource bound into the object (a new object id) gets a new allocation.
    struct NativeBuffer {
        uint32_t id = 0;        // engine resource id (identity >> 32)
        uint64_t size = 0;
        int block = -1;         // geo_blocks allocation once uploaded
        uint64_t off = 0;
        std::shared_ptr<const std::vector<uint8_t>> pending;  // bytes not uploaded yet
        std::shared_ptr<const std::vector<uint8_t>> cpu;      // index buffers: the bytes, for draws that need them on the CPU
    };
    std::shared_mutex nbuf_mu;  // the table; taken after m when both are needed
    std::atomic<uint64_t> nbuf_gen{1};  // bumped whenever a buffer's native allocation appears, changes or goes
    std::unordered_map<uint64_t, NativeBuffer> nbuf;  // key: engine buffer object
    std::deque<std::pair<uint64_t, uint32_t>> nbuf_q;  // (object, id) to upload [ntex_qm]
    std::atomic<uint64_t> nbuf_events{0}, nbuf_moves{0}, nbuf_uploads{0}, nbuf_bytes{0}, nbuf_retired{0},
        nbuf_rejected{0}, nbuf_lookups{0}, nbuf_unready{0}, nbuf_unowned{0}, nbuf_first_use{0}, nbuf_ns{0};
    void native_buffer_event(uint64_t obj, uint64_t res, uint64_t base, uint64_t size, bool index);
    // The memory of the vertex buffers the engine writes through vertex_buffer_lock (kind 1): host-visible
    // geometry blocks (device-local too where the GPU offers it), mapped for good. The engine writes its
    // vertices straight into them and draws read them where they are: no copy, no upload. Each lock gets new
    // memory (the old allocation retires once the GPU is done with it), as a PC driver renames a buffer
    // mapped for a discarding write. One entry per buffer object.
    struct DynamicBuffer {
        int block = -1;
        uint64_t off = 0, size = 0;
        uint32_t id = 0;     // engine resource id, once the engine has published the buffer
        uint64_t born = 0;   // nbuf_sweeps when allocated
    };
    std::unordered_map<uint64_t, DynamicBuffer> dyn;  // key: engine buffer object [nbuf_mu]
    std::atomic<size_t> geo_published{0};  // geo_blocks readable without geo_block_m
    std::atomic<uint64_t> dyn_allocs{0}, dyn_bytes{0}, dyn_failed{0}, nbuf_sweeps{0};
    void* dynamic_buffer_memory(uint64_t obj, uint64_t bytes);
    bool dynamic_at(uint64_t address, Draw::NativeGeometry& out) const;
    bool native_buffer_upload(uint64_t obj, uint32_t id, bool into_current = false);  // [m]
    bool native_buffer(const Draw::Res& r, Draw::NativeGeometry& out);
    void native_buffer_sweep();
    void resolve_material(Draw* d, unsigned parts = kMaterialAll);
    void load_shader(const LoadJob& j);
    void prefetch(const LoadJob& j) {
        if (!load_on) return;
        {
            std::lock_guard lk(load_m);
            if (!load_pending.insert(load_key(j)).second) return;
            if(load_q.size()>=20000){
                load_pending.erase(load_key(load_q.front()));
                load_q.pop_front();
                ++ld_dropped;
            }
            load_q.push_back(j);
        }
        load_cv.notify_one();
    }
    bool list_rec = false;
    // Dynamic memory without write tracking: the CPU writes the engine announces (dynamic
    // texture unlocks, copy-queue writes) bump a generation per tracked range (dynamic textures,
    // small render targets the CPU may rewrite); a copy is current while its generation is.
    std::mutex dyn_m;
    std::vector<std::pair<uint64_t, uint64_t>> dyn_q;              // (address, size) written, not applied yet
    std::map<uint64_t, std::pair<uint64_t, uint64_t>> dyn_mem;     // base -> (size, generation)   [under m]
    std::unordered_set<uint64_t> dyn_targets;                       // (bases of render targets among them)
    uint64_t dyn_target_bumps = 0;
    uint64_t dyn_events = 0, dyn_bumps = 0, dyn_verify_hits = 0, dyn_verify_missed = 0, dyn_late = 0;
    // The list's copy commands (DMA_DATA), done before its textures are prepared (the engine
    // copies first, e.g. streamed mips or new glyphs, then draws with the result); the textures
    // whose memory they write are marked stale.
    uint64_t dma_stale = 0;
    void run_copies(Draw* const* items, size_t count, bool include_writes = false) {
        std::vector<std::pair<uint64_t, uint64_t>> ranges;
        for (size_t i = 0; i < count; ++i) {
            Draw* d = items[i];
            if (include_writes && d->kind == Draw::WriteData) {
                const uint64_t n = d->inline_vertices.size();
                if (n && d->caller >= 0x10000 && guest_region_extent(d->caller) >= n) {
                    std::memcpy(reinterpret_cast<void*>(d->caller), d->inline_vertices.data(), n);
                    ranges.emplace_back(d->caller, n);
                    dma_texture_check(d->caller, n);
                }
                continue;
            }
            if (d->kind != Draw::Dma)continue;
            if(d->dma_checked){
                if(!guest_move_current_spans(d->caller,d->index_addr,d->count,d->dma_dst_spans,d->dma_src_spans)){
                    log("native renderer: rejected expired or invalid ordered copy %#llx -> %#llx (%u bytes)",
                        (unsigned long long)d->index_addr,(unsigned long long)d->caller,d->count);
                    // Completion callbacks must not claim a copy succeeded.
                    std::abort();
                }
            } else if (d->caller < 0x10000 || guest_region_extent(d->caller) < d->count) continue;
            else if (d->prim == 2) {
                auto* w = reinterpret_cast<uint32_t*>(d->caller);
                for (uint32_t k = 0; k < d->count / 4; ++k) w[k] = d->instances;
            } else if (d->index_addr >= 0x10000 && guest_region_extent(d->index_addr) >= d->count) {
                std::memmove(reinterpret_cast<void*>(d->caller), reinterpret_cast<const void*>(d->index_addr), d->count);
            } else continue;
            if (!d->count) continue;
            g_dma_bytes += d->count;
            ranges.emplace_back(d->caller, d->count);
            dma_texture_check(d->caller, d->count);
        }
        if (ranges.empty()) return;
        // A later draw may bind the same constant address after its contents
        // were rewritten. Do not reuse the earlier draw's copied stage table.
        if (include_writes) rc().dstate.stage_valid[0] = rc().dstate.stage_valid[1] = false;
        // Preserve actual copy order above. Only the subsequent notification
        // ranges are merged; visit the native image table once per list.
        ranges = native_ranges::merged_writes(ranges);
        // Update watched generations directly: do not enqueue the same DMA
        // writes for a second full texture-cache invalidation in pre_pass.
        {
            dyn_events += ranges.size();
            for(auto& [base,entry]:dyn_mem){
                if(!native_ranges::overlaps(ranges,base,std::max<uint64_t>(entry.first,1)))continue;
                ++entry.second;
                ++dyn_bumps;
                if(dyn_targets.count(base))++dyn_target_bumps;
            }
        }
        auto overlaps = [&](uint64_t a, uint64_t n) { return native_ranges::overlaps(ranges, a, n); };
        bool changed = false;
        for (auto& [key, img] : textures) {
            if (!img || img->stale) continue;
            if (overlaps(img->src_addr, img->src_size)) {
                img->stale = true;
                ++dma_stale;
                changed = true;
            }
        }
        (void)changed;  // (stale textures are copied again in place by the next pre-pass: views stay valid)
    }
    // D1_NG_LOG_DMA_TEX: (diagnostics) copy-queue writes into memory a texture copy was made from
    void dma_texture_check(uint64_t dst, uint64_t n) {
        static const bool on = std::getenv("D1_NG_LOG_DMA_TEX") != nullptr;
        if (!on) return;
        static int told = 0;
        for (auto& [k, img] : textures)
            if (img && img->overlaps_source(dst, dst + n)) {
                ++dma_tex_hits;
                if (told++ < 40)
                    log("native renderer: copy-queue write %#llx +%llu into texture %#llx %ux%u fmt %d (%s)", (unsigned long long)dst,
                        (unsigned long long)n, (unsigned long long)img->src_addr, img->w, img->h, int(img->format),
                        "dynamic");
            }
    }
    uint64_t dma_tex_hits = 0, feedback_draws = 0, cpu_stale = 0;
    uint64_t texture_range_rejects=0, split_partial_kept=0, split_descriptor_rejects=0, texture_upload_failures=0;
    uint64_t resident_descriptor_hits=0,split_layout_guesses=0,expired_texture_epochs=0;
    uint64_t texture_cohort_splits=0,texture_draw_epoch_conflicts=0,unused_texture_slots=0;
    uint64_t top_only_uploads=0,texture_view_mismatches=0,contiguous_high_uploads=0;
    std::atomic<uint64_t> expired_gpu_results{0};  // query results whose guest mapping expired before they landed
    void apply_cpu_writes() {
        std::vector<std::pair<uint64_t, uint64_t>> q;
        {
            std::lock_guard lk(dyn_m);
            q.swap(dyn_q);
        }
        if (q.empty()) return;
        dyn_events += q.size();
        const auto ranges = native_ranges::merged_writes(q);
        auto overlaps = [&](uint64_t base, uint64_t size) { return native_ranges::overlaps(ranges, base, size); };
        // A notification can overlap multiple nested watched allocations.
        // A predecessor lookup at the write address misses earlier, wider
        // intervals. Visit each watched range once against the merged writes.
        for (auto& [base, entry] : dyn_mem) {
            if (!overlaps(base, std::max<uint64_t>(entry.first, 1))) continue;
            ++entry.second;
            ++dyn_bumps;
            if (dyn_targets.count(base)) ++dyn_target_bumps;
        }
        bool changed = false;
        for (auto& [key, img] : textures) {
            if (!img || img->stale) continue;
            if (!overlaps(img->src_addr, img->src_size)) continue;
            img->stale = true;
            ++cpu_stale;
            changed = true;
            static int told = 0;
            if (std::getenv("D1_NG_LOG_DYN") && told++ < 30)
                log("native renderer: CPU write into texture %#llx %ux%u fmt %d (%s): copied again",
                    (unsigned long long)img->src_addr, img->w, img->h, int(img->format),
                    "dynamic");
        }
        (void)changed;  // (copied again in place by the next pre-pass: views stay valid)
    }
    // the generation of a range of memory that is no engine resource (bumped by the writes the engine announces)
    uint64_t mem_watch(uint64_t base, uint64_t size) {
        auto& e = dyn_mem[base];
        e.first = std::max(e.first, size);
        return e.second + 1;
    }
    uint64_t mem_version(uint64_t base, uint64_t size) {
        auto it = dyn_mem.find(base);
        return it == dyn_mem.end() ? ~0ull : it->second.second + 1;
    }
    std::atomic<uint64_t> lr_lists{0}, lr_ns{0}, lr_wait_ns{0}, lr_sub_ns{0}, lr_runs{0}, lr_resolve_locked{0}, lr_lock_why[3]{};  // (statistics)
    // The engine's render-target records (engine/gfx/render_target_records.h): each record's image is
    // made at the engine's own fill (record_filled, under the lock), and the T# the fill made names it
    // (publish_desc) for the draws that sample it.
    size_t rec_n = 0;
    std::atomic<uint64_t> rec0{0};  // (address of record 0, once the first fill has placed the table)
    // Each T# a record's fill made -> the image it reads (bit 1: its stencil). Written under the lock at
    // the fills, read lock-free at the draw calls (a sequence per entry; the words are compared).
    // The engine passes T#s on by value (its own copies, 0081c4b0, and its users' structures), so the
    // words are what names the target; an entry stays until the same words name another image.
    struct DescEntry {
        std::atomic<uint32_t> seq{0};
        uint32_t words[8]{};
        std::atomic<uintptr_t> img{0};
    };
    static constexpr size_t kDescEntries = 4096;
    std::unique_ptr<DescEntry[]> descs = std::make_unique<DescEntry[]>(kDescEntries);
    std::atomic<uint64_t> desc_gen{0};  // changes with every publication (record_target_generation)
    void publish_desc(const uint32_t* t, uintptr_t img);
    uintptr_t find_desc(const uint32_t* t) const;
    uint64_t rec_fills = 0, rec_made = 0, rec_releases = 0;
    std::atomic<uint64_t> rec_samples{0}, cpu_texture_samples{0}, cpu_texture_late_copies{0};  // (statistics)
    void record_filled(const uint32_t* rec);
    void record_released(const uint32_t* rec);
    void record_tsharp_only(const uint32_t* rec);
    uint64_t rec_tsharp_only = 0;
    ViewHandle record_view(Image* img, bool stencil, const uint32_t* t);
    // Native placement in the engine's render-target region (0x81A8F0: 0x1C200000 bytes, class 0xE):
    // how a target's Vulkan memory need compares with the bytes the engine gives it there.
    uint64_t rec_region = 0, rec_over = 0, rec_out = 0;
    double rec_ratio_max = 0;
    uint64_t rec_align_max = 0;
    bool from_record = false;  // (color_target / depth_target called for a record fill)
    // Each target a record's fill made, by the register words of the fill (record +0x88 colour,
    // +0x54 depth). The engine binds a target by passing those words on by value, so a binding names
    // its record's image by them; the view word (slice range) is left out, as a binding of one slice
    // of a layered target names the same record. Under the lock.
    struct RegKey {
        uint32_t n = 0;
        uint32_t w[13] = {};
        bool operator==(const RegKey& o) const { return n == o.n && std::memcmp(w, o.w, n * 4) == 0; }
    };
    struct RegKeyHash { size_t operator()(const RegKey& k) const { return size_t(hash_bytes(k.w, k.n * 4)) ^ k.n; } };
    static RegKey reg_key(const uint32_t* regs, bool depth) {
        RegKey k;
        k.n = depth ? 13 : 11;
        std::memcpy(k.w, regs, k.n * 4);
        k.w[depth ? 8 : 3] = 0;  // (CB_COLOR_VIEW / DEPTH_VIEW: the slices this binding renders)
        return k;
    }
    std::unordered_map<RegKey, Image*, RegKeyHash> rec_targets;
    uint64_t binds_by_record = 0, binds_display = 0, binds_unrecorded = 0;
    Image* make_color_target(const uint32_t* c, uint64_t base, VkFormat f, uint32_t w, uint32_t h, uint32_t swap);
    Image* bind_depth(const uint32_t* d, Image* img, bool bind);
    // The display buffers the video-out registration declared, and the image each one renders to.
    struct Display { uint64_t base = 0; Image* img = nullptr; };
    Display displays[16];
    std::mutex display_m;
    Image** display_target(uint64_t base);
    void display_buffers(int start, const uint64_t* bases, int n);
    Image* record_bound(const uint32_t* regs, bool depth);
    uint64_t rec_region_base = 0;  // (address of the engine's region base: table +0x155D0)
    std::mutex pass_stats_m;
    std::unordered_map<uint64_t, uint32_t> pass_lists;  // engine pass -> lists that drew in it (this interval)
    uint64_t pass_draws = 0;
    std::atomic<uint64_t> lr_pre_free{0}, lr_fb_locked{0};  // (runs whose feedback check needed the lock)  // (the pre-pass's texture views, resolved without the lock)
    std::atomic<uint64_t> lr_fast_draws{0}, lr_slow_draws{0}, lr_target_draws{0}, lr_refused_draws{0};  // (draws recorded at the call into the open pass / through recording_add)
    std::atomic<uint64_t> lr_phase[7]{};  // locked: pre-pass, targets, feedback, resolve, pass begin; unlocked: draws; locked: end
    // A list recorded as the engine builds it: each segment (the items since the last target binding)
    // is recorded into the list's own command buffer when the context binds new targets, not replayed
    // at the list's end (docs/native-port-plan.md, renderer step 2).
    struct ListRecording;
    bool recording_add(ListRecording& L, Draw* const* items, size_t n);
    bool recording_draw(ListRecording& L, Draw* d, bool self_contained);
    bool recording_end(ListRecording& L, uint32_t& handle);
    void recording_abort(ListRecording& L);
    void pre_pass(Draw* const* draws, size_t count, std::unique_lock<std::mutex>& lk, const std::function<void()>& relock);
    void submit_recorded(const std::vector<uint32_t>& handles);
    void discard_recorded(uint32_t handle);
    Recorder main_rec;
    static thread_local Recorder* tr;  // this thread's recorder (null: the main one)
    Recorder& rc() { return tr ? *tr : main_rec; }
    std::atomic<uint64_t> submit_seq{0};
    // pipeline() results by a hash of everything they depend on, valid for one targets_gen
    struct PipeMemo { uint64_t key = 0, gen = 0; Pipeline* p = nullptr; };
    std::vector<PipeMemo> pipe_memo = std::vector<PipeMemo>(1u << 14);
    // submissions
    void begin_record();
    void submit(const VkSemaphoreSubmitInfo* wait = nullptr, const VkSemaphoreSubmitInfo* signal = nullptr);
    void submit_sub(uint32_t i, const VkSemaphoreSubmitInfo* wait = nullptr, const VkSemaphoreSubmitInfo* signal = nullptr);
    void submit_recorded_group(const uint32_t* slots,size_t count);
    uint64_t grouped_submissions=0,queue_calls_saved=0;
    uint64_t min_live_submit() const;
    uint64_t oldest_ring() const;
    uint64_t ring_oldest = 0;  // a lower bound of oldest_ring()
    uint64_t ring_worker_reserved=0,ring_worker_payload=0;
    VkSemaphore timeline = VK_NULL_HANDLE;  // value = serial of the last completed submission
    // end-of-pipe work (after_gpu): run by the completion thread when its serial is done
    struct Done { uint64_t serial; std::function<void()> fn; };
    std::mutex done_m;
    std::condition_variable done_cv;
    std::deque<Done> done_q;
    std::thread done_thread;
    void completion_loop();
    void write_results(uint32_t i, uint64_t serial);
    std::unique_ptr<std::atomic<uint64_t>[]> res_state;    // per submission slot: serial << 2 | 0 results pending, 1 being written, 2 written
    std::deque<std::pair<uint64_t, uint32_t>> done_subs;   // (serial, slot) submitted, results not taken yet [done_m]
    // images and geometry regions dropped while recordings that may use them are in progress
    struct Dead { uint64_t tag; std::unique_ptr<Image> img; std::array<uint64_t, 3> geo; };
    std::mutex grave_m;
    std::vector<Dead> grave;
    // D1_NG_CHECK_LIFETIME (test switch): every geometry allocation a draw binds must be live when it is
    // bound, and must not be freed while a recording that bound it is recording, recorded or in flight.
    bool lt_on = std::getenv("D1_NG_CHECK_LIFETIME") != nullptr;
    std::mutex lt_m;
    std::vector<std::map<uint64_t, uint64_t>> lt_live;  // per geometry block: offset -> size
    std::atomic<uint64_t> lt_refs_n{0}, lt_stale{0}, lt_early{0};
    void lt_ref(VkBuffer b, uint64_t offset);
    void bury(std::unique_ptr<Image> img);
    void reap();
    void retire_one(bool known_complete=false,bool reclaim=true);
    void retire_completed();
    void wait_serial(uint64_t serial);
    void wait_idle() { wait_serial(serial_next - 1); }
    void submit_and_wait() {
        submit();
        wait_idle();
    }
    // push descriptors (Vulkan 1.4 core): the pixel shader's bindings are written straight into
    // the command buffer instead of allocating and updating a descriptor set per draw
    PFN_vkCmdPushDescriptorSetKHR push_fn = nullptr;
    uint32_t max_push = 0;
    void barrier();
    void before_upload(Image* img);
    void flush_uploads();
    // bind = false (the pre-pass): create the image, but leave which image an address names
    // to the draws themselves, in order (a draw that reads last frame's contents of an
    // address must not see an image a later draw in this submission renders to)
    Image* color_target(const uint32_t* c, bool bind = true);
    VkImageView attachment_view(Image* img);
    Image* depth_target(const uint32_t* d, bool bind = true);
    std::unordered_set<uint64_t> target_bases;  // every address ever rendered to
    bool reload_all = false;
    // stencil clears that keep some bits (the engine clears stencil with a draw that honours the
    // write mask; vkCmdClearAttachments cannot)
    VkShaderModule fullscreen_vs = VK_NULL_HANDLE;
    VkPipelineLayout empty_layout = VK_NULL_HANDLE;
    std::unordered_map<uint64_t, VkPipeline> stencil_clear_pipes;
    void masked_stencil_clear(Image* depth, uint32_t value, uint32_t write_mask, const VkRect2D& rect);
    // occlusion queries and predication (GCN ZPASS_DONE / SET_PREDICATION)
    static constexpr uint32_t kQueries = 2048, kPredSlots = 4096;
    Buffer pred_buf;             // 32-bit predicates for conditional rendering, one slot per query address
    struct PredSlot { uint32_t slot; uint64_t mapping; };
    std::unordered_map<uint64_t, PredSlot> pred_slots;
    Buffer pred_scratch;
    VkDescriptorSetLayout pred_set_layout = VK_NULL_HANDLE;
    VkDescriptorPool pred_pool = VK_NULL_HANDLE;
    VkDescriptorSet pred_set = VK_NULL_HANDLE;
    VkPipelineLayout pred_layout = VK_NULL_HANDLE;
    VkPipeline pred_reduce = VK_NULL_HANDLE;
    bool pred_reduce_failed = false;
    bool init_pred_reduce();
    bool write_predicate(uint32_t slot, uint32_t first, uint32_t end, bool prepared = false);
    uint64_t zcount_base = 0;    // occlusion counter value before the oldest unwritten submission
    void q_begin();
    void q_end();
    uint32_t pred_slot(uint64_t base, uint64_t mapping);
    void zpass(uint64_t dest);
    void predicate(uint64_t base, bool draw_if_visible);
    void store_query_predicates();
    void write_zpass_results(Sub& sb);
    struct TraceRec { uint64_t ps, vs, caller, off; uint32_t bytes, w, blend, count; };
    std::vector<TraceRec> traces;  // D1_NG_TRACE
    std::unordered_map<uint64_t, Image*> stencil_by_base;  // separate stencil planes of depth targets (DB_STENCIL_*_BASE)
    std::unordered_map<uint64_t, std::vector<Image*>> images_by_base;  // every render target image per address
    Image* target_for(const fmt::TSharp& ts);
    ViewHandle texture_view(const uint32_t* t, gcn::TexDim dim);
    const ViewHandle* existing_view(Image* img, VkImageViewType type, VkComponentMapping comp, uint32_t base_level);
    // Prepared linear bytes are optional and only valid for the full, non-streamed surface.
    Image* upload_texture(const uint32_t* t);
    void texture_written(const uint32_t* t);
    std::atomic<uint64_t> source_writes{0};  // (statistics: texture_written calls)
    // lk: the renderer lock, which may be released on entry; taken only for what needs it
    void resolve_draw_resources(Draw* const* draws, size_t count, std::unique_lock<std::mutex>* lk = nullptr,
                                bool* refused = nullptr);
    struct DiskPipeSpec {
        uint64_t vs_hash = 0, ps_hash = 0;
        uint64_t tex_sig[2] = {};
        uint64_t vb_sig = 0;
        uint16_t vb_stride[16] = {};
        uint8_t vb_format[16] = {};  // data format | number format << 4
        RenderState state{};
        uint16_t color_fmt[8] = {};
        uint16_t depth_fmt = 0;
        uint8_t depth_stencil = 0, tex_dk[2][16] = {}, pad[9] = {};
    };
    static_assert(sizeof(DiskPipeSpec) == 184, "no implicit padding: specs are hashed and stored as bytes");
    // Translated shaders on disk (<pipeline cache>.shaders): key -> where its Result is in shader_disk.
    // Written by this translator build only; new translations are appended when the caches are saved.
    // The file stays on disk: it is a run of zstd frames (each about 1 MiB of records); the index says which
    // frame and where in it, and a lookup decompresses that frame (a few kept). (The whole game's shaders are
    // about 1 GiB uncompressed.)
    std::string shader_disk_path;
    struct DiskFrame { uint64_t file_off; uint32_t comp_size; };
    std::vector<DiskFrame> shader_disk_frames;
    std::vector<std::pair<uint32_t, std::vector<uint8_t>>> shader_disk_recent;  // (frame, records), newest last
    const uint8_t* shader_disk_frame(uint32_t frame);
    std::unordered_map<uint64_t, std::pair<size_t, uint32_t>> shader_disk_index;
    // the texture slots each shader's code uses (a property of the code): known before its first draw,
    // so the first lookup already has the canonical key the cache was written under
    std::unordered_map<uint64_t, uint16_t> shader_disk_masks;
    std::vector<uint8_t> shader_disk_new;  // records not yet on disk
    bool shader_disk_fresh = false;        // the file must be started over (missing or another build's)
    uint64_t shader_disk_hits = 0;
    // translations the cache could not supply: looked up under another key than it was saved under /
    // a variant of known code / code not in the cache / not cacheable (no content hash)
    uint64_t shader_miss_key = 0, shader_miss_variant = 0, shader_miss_code = 0, shader_miss_uncacheable = 0;
    void load_shader_disk();
    static std::string shader_disk_id() { return "D1SHADERS3\n" + gcn::recompiler_build_id() + "\n"; }
    std::vector<DiskPipeSpec> pipe_specs;
    std::vector<uint8_t> spec_warmed;
    std::unordered_set<uint64_t> pipe_spec_hashes;
    // Shader object addresses are recyclable. Native modules are keyed by
    // code + metadata; pointer/epoch keys are only fast lookup handles.
    static uint64_t shader_object_key(const uint8_t* obj, bool vs, uint64_t res) {
        return mix(mix(uint64_t(obj), res), vs);
    }
    struct ShaderRef { const uint8_t* obj = nullptr; uint64_t res = 0; };
    std::unordered_map<uint64_t, uint64_t> obj_code_hash;
    std::unordered_map<uint64_t, ShaderRef> hash_to_obj;
    std::unordered_map<uint64_t, std::vector<size_t>> warm_specs_by_shader;
    mutable std::shared_mutex shader_mask_m;
    std::atomic<uint64_t> shader_mask_epoch{1};
    std::unordered_map<uint64_t, uint64_t> obj_tex_mask64;
    uint64_t shader_code_hash(const uint8_t* obj, bool vs, uint64_t res);
    uint64_t shader_tex_mask64(const uint8_t* obj, bool vs, uint64_t res) const;
    void publish_shader_mask(uint64_t key, uint16_t mask);
    void warm_shader_specs(const uint8_t* obj, bool vs, uint64_t res);
    void load_pipeline_specs();
    // Native resource identity plus canonical image interpretation. The
    // original T# is retained only for dynamic, unregistered allocations.
    static TextureKey tex_key(const uint32_t* t, uint64_t res) {
        return texture_key(t,res);
    }
    void evict_textures();
    uint16_t sampler_id(const uint32_t* s, bool nearest = false);
    // (called with pipe_m held; it is released while a shader translates)
    // detach: the precompile's own copy, kept out of `shaders` (null result: a draw already has it)
    Shader* shader(const Draw& dr, bool vs, const gcn::TexDim* dims, const uint8_t* kinds, uint32_t uint_in = 0,
                   uint32_t sint_in = 0, uint32_t scaled_in = 0, std::unique_ptr<Shader>* detach = nullptr);
    // what this GPU supports per format (cached): vertex buffers, sampling, rendering
    std::mutex fmt_m;
    std::unordered_map<uint32_t, VkFormatProperties> fmt_props;
    VkFormatProperties format_props(VkFormat f) {
        std::lock_guard lk(fmt_m);
        auto it = fmt_props.find(uint32_t(f));
        if (it != fmt_props.end()) return it->second;
        VkFormatProperties p{};
        vkGetPhysicalDeviceFormatProperties(ctx.gpu, f, &p);
        fmt_props[uint32_t(f)] = p;
        return p;
    }
    bool vertex_ok(VkFormat f) {
        // D1_NG_NO_SCALED=1: (testing) as on a GPU without SCALED vertex formats
        static const bool no_scaled = std::getenv("D1_NG_NO_SCALED") != nullptr;
        if (no_scaled) {
            switch (f) {
            case VK_FORMAT_R8_USCALED: case VK_FORMAT_R8_SSCALED: case VK_FORMAT_R8G8_USCALED: case VK_FORMAT_R8G8_SSCALED:
            case VK_FORMAT_R16_USCALED: case VK_FORMAT_R16_SSCALED: case VK_FORMAT_R16G16_USCALED: case VK_FORMAT_R16G16_SSCALED:
            case VK_FORMAT_R8G8B8A8_USCALED: case VK_FORMAT_R8G8B8A8_SSCALED: case VK_FORMAT_R16G16B16A16_USCALED:
            case VK_FORMAT_R16G16B16A16_SSCALED: case VK_FORMAT_A2B10G10R10_USCALED_PACK32: case VK_FORMAT_A2B10G10R10_SSCALED_PACK32:
                return false;
            default: break;
            }
        }
        return (format_props(f).bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT) != 0;
    }
    // a vertex attribute's format on this GPU: SCALED formats it cannot read are fetched as
    // integers and converted in the shader (scaled_u / scaled_s)
    VkFormat vertex_format_here(uint32_t dfmt, uint32_t nfmt, bool& scaled_u, bool& scaled_s) {
        scaled_u = scaled_s = false;
        VkFormat f = vertex_format(dfmt, nfmt);
        if (f == VK_FORMAT_UNDEFINED) return VK_FORMAT_R32G32B32A32_SFLOAT;
        if (vertex_ok(f)) return f;
        if (nfmt == 2 || nfmt == 3) {
            const VkFormat i = vertex_format(dfmt, nfmt == 2 ? 4 : 5);
            if (i != VK_FORMAT_UNDEFINED && vertex_ok(i)) {
                (nfmt == 2 ? scaled_u : scaled_s) = true;
                static std::atomic<int> told{0};
                if (told++ < 8) log("native renderer: vertex format %d is not supported by this GPU: read as %d and converted in the shader", int(f), int(i));
                return i;
            }
        }
        static std::mutex lm;
        static std::unordered_set<int> told;
        std::lock_guard lk(lm);
        if (told.insert(int(f)).second) log("native renderer: vertex format %d (data format %u, number format %u) is NOT supported by this GPU", int(f), dfmt, nfmt);
        return f;
    }
    Pipeline* pipeline_resolve(const Draw& dr, Image* const* colors, Image* depth);
    void begin_pass(Image* const* colors, Image* depth, bool secondaries = false);
    // parallel recording of runs of plain draws (secondary command buffers, worker threads)
    struct Workers {
        std::vector<std::thread> threads;
        std::mutex m;
        std::condition_variable cv, done_cv;
        std::vector<std::function<void()>> jobs;
        size_t pending = 0;
        bool quit = false;
    } wk;
    uint32_t rec_threads = 0;   // worker threads (0: everything on the submitting thread)
    uint32_t rec_min_run = 256;  // fewest draws in a pass worth splitting
    uint64_t par_runs = 0, par_draws = 0;
    uint64_t native_stage_reuse=0,inline_run_draws=0,inline_runs=0;
    uint64_t native_view_cache_hits=0,native_view_cache_misses=0;
    uint64_t t_pre_shader_ident=0,t_pre_shader_mask=0;
    uint64_t t_pre_writes=0,t_pre_views=0,t_pre_geometry=0,t_run_resolve=0,t_run_feedback=0,
             t_run_worker_wall=0,t_run_worker_wait=0;
    uint64_t native_geometry_bindings=0;
    uint64_t batched_draws=0,indirect_batches=0;
    void start_workers();
    VkCommandBuffer secondary(uint32_t worker);
    void end_pass();
    void attachment_barrier(bool everything, const std::vector<Image*>* readable = nullptr);
    void order_attachments(Image* const* imgs, size_t n);
    void flush_targets(const Draw& d);
    Image* flushed_image(const uint32_t* regs, bool depth);
    std::atomic<uint64_t> syncs{0}, syncs_at_pass_end{0}, syncs_coalesced{0};
    // engine target flushes: calls, and per named target: no native image, already readable, readable at the
    // open pass's end, given a barrier now (and how many of those ended the open pass); draws sampling
    // a target no flush has made readable (a blocker: the engine always flushes before sampling)
    std::atomic<uint64_t> target_flushes{0}, flush_no_image{0}, flush_clean{0}, flush_at_pass_end{0}, flush_now{0},
        flush_split_pass{0}, unflushed_samples{0};  // (statistics: the engine's sync points recorded as barriers)
    std::atomic<uint64_t> pass_ends{0}, attach_orders{0};  // (statistics: passes ended, attachments ordered after one)
    bool target_current(uint64_t base);
    uint32_t first_missing_mip(const fmt::TSharp& ts, const fmt::FormatInfo& fi, const tiling::Surface& sf, bool is3d, const uint8_t* source=nullptr);
    void fill_missing_mips(uint32_t first, uint8_t* staging, const std::vector<uint64_t>& off, const std::vector<uint64_t>& sizes,
                           const fmt::TSharp& ts, const fmt::FormatInfo& fi, const tiling::Surface& sf, bool is3d);
    void skip(const char* why) {
        ++st.skipped;
        ++st.skip[why];
    }
    // a recording context for draw(): the command buffer, its state filter, and what it adds to
    // the statistics (merged after the run)
    struct Rec {
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        DrawState* ds = nullptr;
        bool parallel = false;
        bool secondary = false; // parent holds Renderer::m while waiting for this worker
        bool fixed_inline_pass = false, inline_pass_started = false;
        bool target_signature_valid = false;
        uint64_t target_color_signature=0,target_depth_signature=0;
        uint64_t t_pipe = 0, t_geo = 0, t_desc = 0, t_cmd = 0, t_idx = 0, t_pbeg = 0, t_vbind = 0, t_state = 0, draws = 0, bytes_vtx = 0, bytes_idx = 0, bytes_cb = 0, predicated = 0, memo_tl = 0;
        uint64_t local_reads = 0;  // draws that read an attachment in place
        // The previous draw's pipeline identity, by value: a draw recorded at its call is reused
        // for the next one, so no pointer to it may be kept.
        struct PipeIdent {
            const void *vs = nullptr, *ps = nullptr;
            uint64_t shader_res[2] = {}, vb_sig = 0, tex_sig[2] = {};
            uint32_t state = 0;
        } last_ident;
        bool last_pipeline_draw = false;
        Pipeline* last_pipeline=nullptr;
        uint64_t last_pipeline_mask_epoch=0;
        uint64_t batched_draws=0,indirect_batches=0,native_geometry_bindings=0;
        uint64_t chunk_pos = 0, chunk_end = 0;  // (parallel) this worker's slice of the ring
        uint64_t chunk_reserved=0,chunk_payload=0;
    };
    std::mutex pipe_m, geo_m, tex_m, set_m, skip_m;
    // Pipeline compiles run on their own threads, never on a thread that records draws or holds pipe_m:
    // a draw whose pipeline is not built yet builds it itself (st.waiting_pipeline), never skips.
    struct PipelineJob;
    std::mutex memo_m;  // pipe_memo
    Pipeline* draw_pipeline(const Draw& dr, Image* const* colors, Image* depth, uint64_t key);
    bool pipeline_now(Pipeline* p);
    void build_pipeline(PipelineJob& j);
    // Pipeline libraries (VK_EXT_graphics_pipeline_library): each part built once per key, by whichever
    // thread needs it first (others wait for that build).
    struct Lib { std::mutex m; VkPipeline p = VK_NULL_HANDLE; bool done = false; };
    std::mutex libs_m;
    std::unordered_map<uint64_t, std::unique_ptr<Lib>> libs;
    std::atomic<uint64_t> precompiled{0};
    std::atomic<uint64_t> libs_built{0}, t_libs{0}, links{0}, t_link{0}, optimised{0}, t_optimise{0};
    VkPipeline library(uint64_t key, const std::function<VkPipeline()>& make);
    VkResult link_pipeline(PipelineJob& j, VkPipeline& out);
    VkPipeline vertex_library(VkShaderModule vs, VkShaderModule gs);
    VkPipeline fragment_library(VkShaderModule ps);
    void precompile_shader(const uint8_t* obj, bool vs);
    void memo_put(uint64_t key, Pipeline* p);
    std::mutex compile_m;
    std::condition_variable compile_cv;
    std::deque<std::shared_ptr<PipelineJob>> compile_queue;
    std::vector<std::thread> compile_threads;
    std::atomic<uint32_t> compiles_queued{0};
    std::atomic<uint64_t> pipelines_built{0};  // the cache files are saved when this moves
    void start_compile_threads();
    void compile_thread();
    uint64_t rec_ring(Rec& r, uint64_t size, uint64_t align = 256);
    uint64_t rec_copy(Rec& r, const void* src, uint64_t size) {
        const uint64_t p = rec_ring(r, std::max<uint64_t>(size, 16));
        if (p != UINT64_MAX) std::memcpy(ring.map + p, src, size);
        return p;
    }
    struct ListRecording {
        Recorder R;
        Rec run;
        std::vector<uint64_t> passes;  // engine passes this list drew in (statistics)
        size_t draws = 0;
        bool queries_reset = false;
        // The render pass the list's last run left open: a later draw into the same targets whose
        // textures and geometry are all native GPU objects is recorded into it at its call
        // (recording_draw), without the lock or a record kept.
        bool pass_open = false;
        uint64_t pass_key = 0;
        Image* colors[8] = {};
        Image* depth = nullptr;
        uint32_t color_regs[5][11] = {};
        uint32_t depth_regs[13] = {};
    };
    void merge(const Rec& r) {
        st.t_pipe += r.t_pipe, st.t_geo += r.t_geo, st.t_desc += r.t_desc, st.t_cmd += r.t_cmd, st.draws += r.draws;
        st.t_idx += r.t_idx, st.t_pbeg += r.t_pbeg, st.t_vbind += r.t_vbind, st.t_state += r.t_state;
        st.bytes_vtx += r.bytes_vtx, st.bytes_idx += r.bytes_idx, st.bytes_cb += r.bytes_cb, st.predicated += r.predicated;
        st.memo_hits += r.memo_tl;
        batched_draws+=r.batched_draws;indirect_batches+=r.indirect_batches;
        local_read_draws+=r.local_reads;
        native_geometry_bindings+=r.native_geometry_bindings;
        ring_worker_reserved+=r.chunk_reserved;ring_worker_payload+=r.chunk_payload;
    }
    void draw(const Draw& dr, Rec& r, Image* const* run_colors, Image* run_depth,
              Draw* const* followers=nullptr,size_t available=0,size_t* consumed=nullptr);
    void draw(Draw& dr) {
        Image* colors[8] = {};
        for (int i = 0; i < 5; ++i) colors[i] = color_target(dr.color[i]);
        Image* depth = depth_target(dr.depth);
        Draw* one = &dr;
        feedback_snapshots(&one, 1, colors, depth);
        resolve_draw_resources(&one, 1);
        Rec r;
        r.cmd = rc().cmd, r.ds = &rc().dstate;
        draw(dr, r, colors, depth);
        merge(r);
    }
    void clear(const Draw& dr);
    void copy_target(const Draw& dr);
    uint64_t target_copies = 0;
    // presentation
    bool make_swapchain(uint32_t w, uint32_t h);
    void destroy_swapchain(bool keep_surface);
    void present(uint64_t addr);
    void end_frame();
    void dump(uint64_t addr, uint32_t w, uint32_t h, uint64_t frame);
    bool save_image(Image* img, const char* path);
    uint64_t frame_first_submit = 0;
    struct PassLog { uint64_t c[5], d; uint32_t draws, clears; uint64_t first_vs, first_ps, caller; std::string tex; };
    std::vector<PassLog> passlog;
    std::map<uint64_t, std::pair<uint64_t, uint64_t>> frame_draws;  // D1_NG_DRAWSTATS
    uint64_t passlog_frame = UINT64_MAX;  // D1_NG_PASSLOG=<executed frame>: list that frame's passes
    uint32_t passlog_count = 1;           // D1_NG_PASSLOG_N: that many consecutive frames
    bool debug = false;
    uint64_t debug_from = 0;  // D1_NG_DEBUG=<executed frame>: log draws and clears from that frame
    int debug_lines = 0;
};

Renderer* g = nullptr;

bool Renderer::init(const Options& o) {
    opt = o;
    if (const char* v = std::getenv("D1_NG_DEBUG")) debug = true, debug_from = std::strtoull(v, nullptr, 10);
    if (const char* v = std::getenv("D1_NG_PASSLOG_N")) passlog_count = uint32_t(std::max(1, std::atoi(v)));
    if (const char* v = std::getenv("D1_NG_PASSLOG"))
        passlog_frame = std::strcmp(v, "world") == 0 ? UINT64_MAX - 1 : std::strtoull(v, nullptr, 10);
    char err[512];
    int gpu = -1;
    if (const char* v = std::getenv("D1_GPU")) gpu = std::atoi(v);
    // window surface extensions when there is a window to present to
    WindowHandles wh;
    const char* inst_exts[2];
    uint32_t n_inst = 0;
    if (opt.window_handles && opt.window_handles(wh))
        n_inst = surface_instance_extensions(wh.type == WindowHandles::kWin32 ? WindowSystem::Win32 : WindowSystem::Xlib,
                                             inst_exts);
    else sc.failed = true;
    if (!sc.failed && !n_inst) {
        log("native renderer: the Vulkan loader has no window surface support; not presenting");
        sc.failed = true;
    }
    if (!create_context(ctx, gpu, inst_exts, n_inst, err, sizeof err)) {
        log("native renderer: %s", err);
        return false;
    }
    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pci.queueFamilyIndex = ctx.queue_family;
    vkCreateCommandPool(ctx.device, &pci, nullptr, &pool);
    if (const char* v = std::getenv("D1_NG_GPU_TIMING"); v && std::atoi(v)) {
        uint32_t n = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(ctx.gpu, &n, nullptr);
        std::vector<VkQueueFamilyProperties> families(n);
        vkGetPhysicalDeviceQueueFamilyProperties(ctx.gpu, &n, families.data());
        if (ctx.queue_family < n) timestamp_bits = families[ctx.queue_family].timestampValidBits;
        log("native renderer: GPU submission timestamp timing %s (%u bits, %.3f ns/tick)",
            timestamp_bits ? "enabled" : "unsupported", timestamp_bits, double(ctx.props.limits.timestampPeriod));
    }
    // command buffers: enough for a few frames of several submissions each
    subs.resize(256);  // ~30 submissions a frame, a few frames in flight
    res_state.reset(new std::atomic<uint64_t>[256]);
    for (int k = 0; k < 256; ++k) res_state[k].store(2);
    for (uint32_t i = 0; i < subs.size(); ++i) {
        VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pci.queueFamilyIndex = ctx.queue_family;
        vkCreateCommandPool(ctx.device, &pci, nullptr, &subs[i].cpool);
        VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cai.commandPool = subs[i].cpool;
        cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cai.commandBufferCount = 1;
        vkAllocateCommandBuffers(ctx.device, &cai, &subs[i].cmd);
        VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        vkCreateFence(ctx.device, &fci, nullptr, &subs[i].fence);
        idle_subs.push_back(uint32_t(subs.size() - 1 - i));
    }
    {
        VkSemaphoreTypeCreateInfo tci{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
        tci.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
        VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &tci};
        if (vkCreateSemaphore(ctx.device, &sci, nullptr, &timeline) != VK_SUCCESS) timeline = VK_NULL_HANDLE;
    }
    uint64_t ring_mb = 256;
    if (const char* v = std::getenv("D1_NG_RING_MB")) ring_mb = std::max<uint64_t>(64, std::strtoull(v, nullptr, 10));
    ring = make_buffer(ring_mb << 20, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT |
                                          VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                                          VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, std::getenv("D1_NG_RING_SYSMEM") == nullptr);
    if (!ring.map) {
        log("native renderer: no host-visible memory for the %llu MiB upload ring", (unsigned long long)ring_mb);
        return false;
    }
    // placeholder textures for unbound slots (black, alpha 0) across all (TexDim, tex_kind) combinations
    begin_record();
    const VkFormat dummy_fmts[3] = {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_UINT, VK_FORMAT_R8G8B8A8_SINT};
    for (int k = 0; k < 4; ++k) {
        const auto dim = gcn::TexDim(k);
        for (int kind = 0; kind < 3; ++kind) {
            dummy[k][kind] = make_image(dummy_fmts[kind], 1, 1, 1, dim == gcn::TexDim::Cube ? 6 : 1, 1,
                                        dim == gcn::TexDim::Cube, dim == gcn::TexDim::Tex3D, false, false);
            if (!dummy[k][kind]) { log("native renderer: mandatory dummy image allocation failed"); return false; }
            VkClearColorValue zero{};
            VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, VK_REMAINING_ARRAY_LAYERS};
            vkCmdClearColorImage(rc().cmd, dummy[k][kind]->image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &r);
            VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vci.image = dummy[k][kind]->image;
            vci.viewType = view_type(dim);
            vci.format = dummy_fmts[kind];
            vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, dim == gcn::TexDim::Cube ? 6u : 1u};
            vkCreateImageView(ctx.device, &vci, nullptr, &dummy_views[k * 3 + kind]);
        }
    }
    submit_and_wait();
    VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    vkCreateSampler(ctx.device, &sci, nullptr, &dummy_sampler);
    // global bindless descriptor table (set 0: bindings 0..11 sampled image arrays, 12 sampler array)
    {
        const VkDescriptorPoolSize sizes[] = {
            {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, gcn::kBindlessImageBindings * gcn::kMaxBindlessViews},
            {VK_DESCRIPTOR_TYPE_SAMPLER, gcn::kMaxBindlessSamplers},
        };
        VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dpci.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
        dpci.maxSets = 4;
        dpci.poolSizeCount = 2;
        dpci.pPoolSizes = sizes;
        if (vkCreateDescriptorPool(ctx.device, &dpci, nullptr, &bindless_pool) != VK_SUCCESS) {
            log("native renderer: failed to create bindless descriptor pool");
            return false;
        }
        VkDescriptorSetLayoutBinding bindings[13]{};
        VkDescriptorBindingFlags bflags[13]{};
        const VkDescriptorBindingFlags uab = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT |
                                             VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT |
                                             VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT;
        const VkShaderStageFlags stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        for (uint32_t b = 0; b < gcn::kBindlessImageBindings; ++b) {
            bindings[b] = {b, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, gcn::kMaxBindlessViews, stages, nullptr};
            bflags[b] = uab;
        }
        bindings[gcn::kBindlessSamplerBinding] = {gcn::kBindlessSamplerBinding, VK_DESCRIPTOR_TYPE_SAMPLER,
                                                  gcn::kMaxBindlessSamplers, stages, nullptr};
        bflags[gcn::kBindlessSamplerBinding] = uab;

        VkDescriptorSetLayoutBindingFlagsCreateInfo bfci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};
        bfci.bindingCount = 13;
        bfci.pBindingFlags = bflags;
        VkDescriptorSetLayoutCreateInfo slci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &bfci};
        slci.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
        slci.bindingCount = 13;
        slci.pBindings = bindings;
        if (vkCreateDescriptorSetLayout(ctx.device, &slci, nullptr, &bindless_layout) != VK_SUCCESS) {
            log("native renderer: failed to create bindless descriptor set layout");
            return false;
        }
        // set 1: the draw's constant buffers, pushed with the draw (the vertex stage's API slots at bindings
        // 0-15, the pixel stage's at 16-31: recompile.h)
        VkDescriptorSetLayoutBinding cbb[32]{};
        for (uint32_t b = 0; b < 32; ++b)
            cbb[b] = {b, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, b < 16 ? VkShaderStageFlags(VK_SHADER_STAGE_VERTEX_BIT) : VkShaderStageFlags(VK_SHADER_STAGE_FRAGMENT_BIT), nullptr};
        VkDescriptorSetLayoutCreateInfo cbl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        cbl.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT;
        cbl.bindingCount = 32, cbl.pBindings = cbb;
        if (vkCreateDescriptorSetLayout(ctx.device, &cbl, nullptr, &cb_layout) != VK_SUCCESS) {
            log("native renderer: failed to create the constant-buffer descriptor set layout");
            return false;
        }
        // set 2: the colour attachments a draw reads in place (local reads), bound with the draw
        VkDescriptorSetLayoutBinding iab[gcn::kMaxLocalReadAttachments]{};
        for (uint32_t b = 0; b < gcn::kMaxLocalReadAttachments; ++b)
            iab[b] = {b, VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo ial{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        ial.bindingCount = gcn::kMaxLocalReadAttachments, ial.pBindings = iab;
        if (vkCreateDescriptorSetLayout(ctx.device, &ial, nullptr, &ia_layout) != VK_SUCCESS) {
            log("native renderer: failed to create the input-attachment descriptor set layout");
            return false;
        }
        const VkDescriptorSetLayout set_layouts[3] = {bindless_layout, cb_layout, ia_layout};
        VkPushConstantRange pcr{stages, 0, gcn::kSlotWordsBytes};
        VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        plci.setLayoutCount = 3;
        plci.pSetLayouts = set_layouts;
        plci.pushConstantRangeCount = 1;
        plci.pPushConstantRanges = &pcr;
        if (vkCreatePipelineLayout(ctx.device, &plci, nullptr, &pipe_layout) != VK_SUCCESS) {
            log("native renderer: failed to create bindless pipeline layout");
            return false;
        }
        VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        dsai.descriptorPool = bindless_pool;
        dsai.descriptorSetCount = 1;
        dsai.pSetLayouts = &bindless_layout;
        if (vkAllocateDescriptorSets(ctx.device, &dsai, &bindless_set) != VK_SUCCESS) {
            log("native renderer: failed to allocate bindless descriptor set");
            return false;
        }
        // Populate all slots of every image array with its dummy view, all slots of sampler array with dummy_sampler
        VkWriteDescriptorSet writes[13]{};
        std::vector<VkDescriptorImageInfo> img_infos[12];
        for (uint32_t b = 0; b < gcn::kBindlessImageBindings; ++b) {
            img_infos[b].assign(gcn::kMaxBindlessViews, {VK_NULL_HANDLE, dummy_views[b], VK_IMAGE_LAYOUT_GENERAL});
            writes[b] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, bindless_set, b, 0, gcn::kMaxBindlessViews,
                         VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, img_infos[b].data(), nullptr, nullptr};
        }
        std::vector<VkDescriptorImageInfo> smp_infos(gcn::kMaxBindlessSamplers, {dummy_sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_GENERAL});
        writes[12] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, bindless_set, gcn::kBindlessSamplerBinding, 0, gcn::kMaxBindlessSamplers,
                      VK_DESCRIPTOR_TYPE_SAMPLER, smp_infos.data(), nullptr, nullptr};
        vkUpdateDescriptorSets(ctx.device, 13, writes, 0, nullptr);
        // what an unbound constant buffer reads: zeros
        cb_zero = make_buffer(gcn::kConstBufferBytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, true, true);
        if (!cb_zero.map) {
            log("native renderer: no memory for the zero constant buffer");
            return false;
        }
        std::memset(cb_zero.map, 0, gcn::kConstBufferBytes);
    }
    // pipeline cache from the last run (the driver checks it matches this GPU and driver)
    {
        std::vector<char> data;
        if (opt.pipeline_cache)
            if (FILE* f = std::fopen(opt.pipeline_cache, "rb")) {
                std::fseek(f, 0, SEEK_END);
                const long n = std::ftell(f);
                std::fseek(f, 0, SEEK_SET);
                if (n > 0) {
                    data.resize(size_t(n));
                    if (std::fread(data.data(), 1, data.size(), f) != data.size()) data.clear();
                }
                std::fclose(f);
            }
        VkPipelineCacheCreateInfo cci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
        cci.initialDataSize = data.size();
        cci.pInitialData = data.empty() ? nullptr : data.data();
        if (vkCreatePipelineCache(ctx.device, &cci, nullptr, &pcache) != VK_SUCCESS) {
            cci.initialDataSize = 0, cci.pInitialData = nullptr;
            vkCreatePipelineCache(ctx.device, &cci, nullptr, &pcache);
        }
        if (!data.empty()) log("native renderer: pipeline cache %.1f MiB from the last run", double(data.size()) / 1048576.0);
        load_pipeline_specs();
        load_shader_disk();
        start_compile_threads();
    }

    opt.frames_in_flight = std::clamp(opt.frames_in_flight, 1u, 4u);
    log("native renderer: %s", ctx.pipeline_caps.c_str());
    log("native renderer: buffer reads past a binding return 0 (robustBufferAccess2; uniform ranges checked to %llu bytes)",
        (unsigned long long)ctx.robust_uniform_alignment);
    log("native renderer: %s, Vulkan %u.%u, %llu MiB upload ring (%s memory, type %u), %u frame%s in flight%s%s", ctx.name,
        VK_API_VERSION_MAJOR(ctx.api_version), VK_API_VERSION_MINOR(ctx.api_version), (unsigned long long)ring_mb,
        ring.type < ctx.memory.memoryTypeCount && (ctx.memory.memoryTypes[ring.type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
            ? "device-local" : "host",
        ring.type,
        opt.frames_in_flight, opt.frames_in_flight == 1 ? "" : "s", sc.failed ? "" : ", presenting to the window",
        opt.frames_dir ? ", writing frames" : "");
    // D1_NG_RECORD_THREADS=<n>: worker threads recording runs of draws in parallel (default:
    // up to 6, leaving four hardware threads for the game; 0 = all on one thread)
    // D1_NG_RECORD_RUN=<n>: fewest draws in one render pass that are split (default 256)
    {
        const uint32_t hw = std::max(1u, std::thread::hardware_concurrency());
        rec_threads = hw >= 6 ? std::min(6u, hw - 4) : 0;
        if (const char* v = std::getenv("D1_NG_RECORD_THREADS")) rec_threads = uint32_t(std::clamp(std::atoi(v), 0, 15));
        if (const char* v = std::getenv("D1_NG_RECORD_RUN")) rec_min_run = uint32_t(std::max(2, std::atoi(v)));
        if (rec_threads) start_workers();
        log("native renderer: recording on %u thread%s (runs of %u+ draws in one pass split)", rec_threads + 1,
            rec_threads ? "s" : "", rec_min_run);
    }
    // Command lists are recorded on the engine thread that closes them (record_list); the queue
    // thread submits them in the engine's order. Lists with memory writes (the GPU copy queue)
    // are still executed at submission.
    list_rec=true;
    log("native renderer: command lists recorded %s", list_rec ? "on the engine's threads as they end" : "at submission");
    start_loader();
    return true;
}

// ---------------------------------------------------------------------------- submissions
void Renderer::begin_record() {
    if (rc().cur != UINT32_MAX) return;
    if (idle_subs.empty()) retire_one();
    if (idle_subs.empty()) return;  // (every submission slot recorded and not yet submitted)
    rc().cur = idle_subs.back();
    idle_subs.pop_back();
    Sub& sb = subs[rc().cur];
    sb.ring_begin = ring_head;
    sb.state = Sub::Recording;
    sb.completion_fence=sb.fence;
    sb.submit_no = rc().submit_no;
    for (VkDescriptorPool p : sb.pools) vkResetDescriptorPool(ctx.device, p, 0);
    sb.pool = 0;
    vkResetFences(ctx.device, 1, &sb.fence);
    vkResetCommandPool(ctx.device, sb.cpool, 0);
    for (auto& w : sb.sec)
        if (w.used) vkResetCommandPool(ctx.device, w.pool, 0), w.used = 0;
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(sb.cmd, &bi);
    if (timestamp_bits) {
        if (!sb.timepool) {
            VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
            qi.queryCount = 2;
            if (vkCreateQueryPool(ctx.device, &qi, nullptr, &sb.timepool) != VK_SUCCESS)
                sb.timepool = VK_NULL_HANDLE;
        }
        if (sb.timepool) {
            vkCmdResetQueryPool(sb.cmd, sb.timepool, 0, 2);
            vkCmdWriteTimestamp2(sb.cmd, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, sb.timepool, 0);
        }
        if (!sb.passpool) {
            VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
            qi.queryCount = 2 * kPassTimings;
            if (vkCreateQueryPool(ctx.device, &qi, nullptr, &sb.passpool) != VK_SUCCESS) sb.passpool = VK_NULL_HANDLE;
        }
        sb.passes.clear();
        if (sb.passpool) vkCmdResetQueryPool(sb.cmd, sb.passpool, 0, 2 * kPassTimings);
    }
    rc().dstate.valid = false;
    rc().dstate.stage_valid[0] = rc().dstate.stage_valid[1] = false;
    rc().cmd = sb.cmd;
    if (bindless_set && pipe_layout)
        vkCmdBindDescriptorSets(sb.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_layout, 0, 1, &bindless_set, 0, nullptr);
    rc().snaps.clear(), rc().snap_key = 0, rc().fresh.clear(), rc().pass_live.clear(), rc().pass_written.clear();
    rc().snap_views.clear();
    rc().pending_uploads.clear();
    barrier();  // earlier submissions' writes before anything here
}

void Renderer::submit(const VkSemaphoreSubmitInfo* wait, const VkSemaphoreSubmitInfo* signal) {
    if (rc().cur == UINT32_MAX) return;
    flush_uploads();
    Sub& sb = subs[rc().cur];
    if (sb.timepool) vkCmdWriteTimestamp2(sb.cmd, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, sb.timepool, 1);
    vkEndCommandBuffer(sb.cmd);
    submit_sub(rc().cur, wait, signal);
    rc().cur = UINT32_MAX;
    rc().cmd = VK_NULL_HANDLE;
}

void Renderer::submit_sub(uint32_t i, const VkSemaphoreSubmitInfo* wait, const VkSemaphoreSubmitInfo* signal) {
    Sub& sb = subs[i];
    VkCommandBufferSubmitInfo cbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    cbi.commandBuffer = sb.cmd;
    VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    si.commandBufferInfoCount = 1;
    si.pCommandBufferInfos = &cbi;
    si.waitSemaphoreInfoCount = wait ? 1 : 0;
    si.pWaitSemaphoreInfos = wait;
    // the timeline semaphore counts completed submissions (waited for without the lock)
    VkSemaphoreSubmitInfo sig[2]{};
    uint32_t nsig = 0;
    if (signal) sig[nsig++] = *signal;
    if (timeline) {
        sig[nsig] = {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
        sig[nsig].semaphore = timeline, sig[nsig].value = serial_next, sig[nsig].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        ++nsig;
    }
    si.signalSemaphoreInfoCount = nsig;
    si.pSignalSemaphoreInfos = sig;
    res_state[i].store(serial_next << 2, std::memory_order_release);
    {
        std::lock_guard dl(done_m);
        done_subs.push_back({serial_next, i});
        while (done_subs.size() > 4096) done_subs.pop_front();  // (no completion thread yet: only the newest matter)
    }
    const uint64_t ts0 = now_ns();
    const VkResult r = vkQueueSubmit2(ctx.queue, 1, &si, sb.fence);
    st.t_submit += now_ns() - ts0;
    if (r != VK_SUCCESS) {
        static int logged = 0;
        if (logged++ < 5) log("native renderer: vkQueueSubmit2 failed (%d)%s", int(r),
                              r == VK_ERROR_DEVICE_LOST ? ": the GPU device was lost" : "");
        // A failed submit will never signal its fence or timeline value. Do not
        // enqueue a fictional in-flight submission and hang the render thread.
        log("native renderer: cannot continue after failed queue submission");
        std::_Exit(1);
    }
    sb.serial = serial_next++;
    sb.completion_fence=sb.fence;
    sb.state = Sub::Inflight;
    inflight.push_back(i);
}

// Consolidate independent command-buffer submissions into one driver
// call without changing their queue order, barriers or logical serials.
// Only an already-recorded list group is eligible; never delay a live
// submission/EOP boundary to collect unrelated future work.
void Renderer::submit_recorded_group(const uint32_t* slots,size_t count){
    if(!count)return;
    if(count==1){submit_sub(slots[0]);return;}
    constexpr size_t cap=32;
    if(count>cap)std::abort();
    std::array<VkCommandBufferSubmitInfo,cap> commands{};
    std::array<VkSemaphoreSubmitInfo,cap> signals{};
    std::array<VkSubmitInfo2,cap> infos{};
    const auto fence=subs[slots[count-1]].fence;
    {
        std::lock_guard dl(done_m);
        for(size_t j=0;j<count;++j){
            const auto i=slots[j];
            auto& sb=subs[i];
            const uint64_t serial=serial_next+j;
            commands[j]={VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
            commands[j].commandBuffer=sb.cmd;
            infos[j]={VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
            infos[j].commandBufferInfoCount=1;
            infos[j].pCommandBufferInfos=&commands[j];
            if(timeline){
                signals[j]={VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
                signals[j].semaphore=timeline;signals[j].value=serial;
                signals[j].stageMask=VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
                infos[j].signalSemaphoreInfoCount=1;
                infos[j].pSignalSemaphoreInfos=&signals[j];
            }
            res_state[i].store(serial<<2,std::memory_order_release);
            done_subs.push_back({serial,i});
        }
        while(done_subs.size()>4096)done_subs.pop_front();
    }
    const uint64_t start=now_ns();
    const auto result=vkQueueSubmit2(ctx.queue,uint32_t(count),infos.data(),fence);
    st.t_submit+=now_ns()-start;
    if(result!=VK_SUCCESS){
        log("native renderer: grouped queue submission failed (%d)",int(result));
        std::_Exit(1);
    }
    for(size_t j=0;j<count;++j){
        auto& sb=subs[slots[j]];
        sb.serial=serial_next++;sb.completion_fence=fence;sb.state=Sub::Inflight;
        inflight.push_back(slots[j]);
    }
    // The owner of the shared fence is last in FIFO retirement order.
    // It cannot be reset until every earlier member has retired.
    ++grouped_submissions;queue_calls_saved+=count-1;
}


// The GPU's results where the game reads them (occlusion counts, small targets): once per
// submission, in submission order, by whichever comes first - the completion thread (without
// the renderer's lock: end-of-pipe labels must not wait for recording) or retire_one.
void Renderer::write_results(uint32_t i, uint64_t serial) {
    uint64_t z = serial << 2;  // (state of that submission: a slot reused since is left alone)
    if (res_state[i].compare_exchange_strong(z, serial << 2 | 1, std::memory_order_acq_rel)) {
        Sub& sb = subs[i];
        write_zpass_results(sb);
        res_state[i].store(serial << 2 | 2, std::memory_order_release);
        return;
    }
    while (res_state[i].load(std::memory_order_acquire) == (serial << 2 | 1)) std::this_thread::yield();
}

void Renderer::retire_one(bool known_complete,bool reclaim) {
    if (inflight.empty()) return;
    const uint32_t i = inflight.front();
    inflight.pop_front();
    Sub& sb = subs[i];
    if(!known_complete){
        const uint64_t tw=now_ns();
        const VkResult waited=vkWaitForFences(ctx.device,1,&sb.completion_fence,VK_TRUE,UINT64_MAX);
        st.t_wait+=now_ns()-tw;
        if(waited!=VK_SUCCESS){
            log("native renderer: completion fence failed (%d); refusing to publish unfinished GPU results",int(waited));
            std::_Exit(1);
        }
    }
    if (sb.timepool) {
        uint64_t ticks[2]{};
        // The submission fence has completed: never add a query wait to the frame.
        if (vkGetQueryPoolResults(ctx.device, sb.timepool, 0, 2, sizeof(ticks), ticks,
                                  sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
            const uint64_t mask = timestamp_bits >= 64 ? UINT64_MAX : (uint64_t(1) << timestamp_bits) - 1;
            const double ns = double((ticks[1] - ticks[0]) & mask) * ctx.props.limits.timestampPeriod;
            st.gpu_span_ns += ns;
            st.gpu_span_max_ns = std::max(st.gpu_span_max_ns, ns);
            ++st.gpu_span_count;
        }
    }
    if (sb.passpool && !sb.passes.empty()) {
        std::vector<uint64_t> t(2 * sb.passes.size());
        if (vkGetQueryPoolResults(ctx.device, sb.passpool, 0, uint32_t(t.size()), t.size() * 8, t.data(), 8,
                                  VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
            const uint64_t mask = timestamp_bits >= 64 ? UINT64_MAX : (uint64_t(1) << timestamp_bits) - 1;
            std::lock_guard lk(pass_timing_m);
            for (size_t k = 0; k < sb.passes.size(); ++k) {
                const Sub::PassMeta& m = sb.passes[k];
                if (!m.ended) continue;
                const double ns = double((t[2 * k + 1] - t[2 * k]) & mask) * ctx.props.limits.timestampPeriod;
                PassTiming& e = pass_timing[{m.w, m.h, uint32_t(m.f0), m.ncolor, m.depth}];
                e.ns += ns, ++e.passes, e.draws += m.draws, e.branchy += m.branchy;
                pass_timing_total_ns += ns;
            }
        }
        sb.passes.clear();
    }
    write_results(i, sb.serial);
    for (auto& b : sb.staging) free_buffer(b);
    sb.staging.clear();
    for (auto& b : sb.geo_staging) free_buffer(b);
    sb.geo_staging.clear();
    sb.geo_staging_used = sb.geo_staging_committed = 0;
    serial_done = std::max(serial_done, sb.serial);
    if (serial_done > serial_done_seen.load()) serial_done_seen.store(serial_done);
    if (lt_on) { std::lock_guard l(lt_m); sb.lt_refs.clear(); }
    sb.state = Sub::Idle;
    idle_subs.push_back(i);
    if(reclaim)reap();
    publish_records_floor();
}

// The oldest recording any submission slot in use (recording, recorded or in flight) made:
// what was dropped before it can be freed.
uint64_t Renderer::min_live_submit() const {
    uint64_t m = UINT64_MAX;
    for (const Sub& sb : subs)
        if (sb.state != Sub::Idle) m = std::min(m, sb.submit_no);
    return m;
}

uint64_t Renderer::oldest_ring() const {
    uint64_t m = ring_head;
    for (const Sub& sb : subs)
        if (sb.state != Sub::Idle) m = std::min(m, sb.ring_begin);
    return m;
}

void Renderer::bury(std::unique_ptr<Image> img) {
    if (!img) return;
    img->lifetime.retire();
    std::lock_guard lk(grave_m);
    grave.push_back({submit_seq.load(), std::move(img), {}});
}

void Renderer::reap() {
    std::vector<Dead> now;
    {
        std::lock_guard lk(grave_m);
        if(grave.empty())return;
        const uint64_t live=min_live_submit();
        auto keep = std::stable_partition(grave.begin(), grave.end(), [&](const Dead& d) { return d.tag >= live; });
        std::move(keep, grave.end(), std::back_inserter(now));
        grave.erase(keep, grave.end());
    }
    for (Dead& d : now) {
        if (d.img) destroy_image(d.img.get());
        else geo_free_now(int(d.geo[0]), d.geo[1], d.geo[2]);
    }
}

// The game's constant memory, imported so the GPU reads it in place (see cmem_base). A GPU without
// VK_EXT_external_memory_host, or one that refuses this memory, cannot run the game: 0 (a blocker).
uint64_t Renderer::constant_memory(void* base, uint64_t size) {
    std::lock_guard lk(m);
    if (cmem_size) return 0;
    auto refuse = [&](const char* why) {
        log("native renderer: BLOCKER: the GPU cannot read the game's constant memory in place: %s", why);
        return uint64_t(0);
    };
    if (!ctx.host_memory_import) return refuse("no VK_EXT_external_memory_host");
    const uint64_t a = std::max<uint64_t>(ctx.host_import_alignment, 1);
    if ((uint64_t(base) | size) & (a - 1)) return refuse("not aligned to the import alignment");
    VkMemoryHostPointerPropertiesEXT hp{VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT};
    if (vkGetMemoryHostPointerPropertiesEXT(ctx.device, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, base, &hp) != VK_SUCCESS)
        return refuse("vkGetMemoryHostPointerPropertiesEXT failed");
    VkExternalMemoryBufferCreateInfo ebi{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO};
    ebi.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT;
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, &ebi};
    bci.size = size;
    bci.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(ctx.device, &bci, nullptr, &cmem_buf) != VK_SUCCESS) return refuse("vkCreateBuffer failed");
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(ctx.device, cmem_buf, &req);
    const uint32_t bits = req.memoryTypeBits & hp.memoryTypeBits;
    uint32_t type = find_memory_type(ctx, bits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (type == UINT32_MAX) {
        vkDestroyBuffer(ctx.device, cmem_buf, nullptr), cmem_buf = VK_NULL_HANDLE;
        return refuse("no host-coherent memory type for it");
    }
    VkImportMemoryHostPointerInfoEXT imp{VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT};
    imp.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT;
    imp.pHostPointer = base;
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &imp};
    mai.allocationSize = size;
    mai.memoryTypeIndex = type;
    if (vkAllocateMemory(ctx.device, &mai, nullptr, &cmem_mem) != VK_SUCCESS || vkBindBufferMemory(ctx.device, cmem_buf, cmem_mem, 0) != VK_SUCCESS) {
        if (cmem_mem) vkFreeMemory(ctx.device, cmem_mem, nullptr), cmem_mem = VK_NULL_HANDLE;
        vkDestroyBuffer(ctx.device, cmem_buf, nullptr), cmem_buf = VK_NULL_HANDLE;
        return refuse("importing it failed");
    }
    cmem_base = uint64_t(base), cmem_size = size;
    log("native renderer: game constant memory at %p (%llu MiB) imported (memory type %u): draws read their constants in place",
        base, (unsigned long long)(size >> 20), type);
    return size;
}

void Renderer::retire_completed() {
    VkFence completed=VK_NULL_HANDLE;
    bool retired=false;
    while(!inflight.empty()){
        const auto fence=subs[inflight.front()].completion_fence;
        if(fence!=completed){
            const auto status=vkGetFenceStatus(ctx.device,fence);
            if(status==VK_NOT_READY)break;
            if(status!=VK_SUCCESS){
                log("native renderer: completion fence status failed (%d)",int(status));std::_Exit(1);
            }
            completed=fence;
        }
        retire_one(true,false);retired=true;
    }
    if(retired)reap();
    publish_records_floor();
}

// (under the lock) every recording below the floor has completed on the GPU
void Renderer::publish_records_floor() {
    const uint64_t floor = min_live_submit();
    records_floor.store(floor == UINT64_MAX ? submit_seq.load() + 1 : floor, std::memory_order_release);
}

void Renderer::wait_serial(uint64_t serial) {
    while (serial_done < serial && !inflight.empty()) retire_one();
}

VkDeviceMemory Renderer::alloc(VkMemoryRequirements req, VkMemoryPropertyFlags required,
                               VkMemoryPropertyFlags preferred, const void* next, uint32_t* type) {
    const auto& props = ctx.memory;
    uint32_t flags[32]{};
    for (uint32_t i=0;i<props.memoryTypeCount;++i) flags[i]=props.memoryTypes[i].propertyFlags;
    const auto order=memory_type_order(req.memoryTypeBits,flags,props.memoryTypeCount,required,preferred);
    for(size_t i=0;i<order.count;++i) {
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.pNext=next;
        ai.allocationSize=req.size;
        ai.memoryTypeIndex=order.indices[i];
        VkDeviceMemory memory=VK_NULL_HANDLE;
        if(vkAllocateMemory(ctx.device,&ai,nullptr,&memory)==VK_SUCCESS) {
            if(type) *type=order.indices[i];
            return memory;
        }
    }
    return VK_NULL_HANDLE;
}

Buffer Renderer::make_native_buffer(uint64_t size, VkBufferUsageFlags usage, VkMemoryPropertyFlags required,
                                   VkMemoryPropertyFlags preferred, bool mapped) {
    if (!size) return {};
    Buffer b;
    b.size=size;
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size=size;
    bci.usage=usage;
    if(vkCreateBuffer(ctx.device,&bci,nullptr,&b.buf)!=VK_SUCCESS) return {};
    VkMemoryDedicatedRequirements dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
    VkMemoryRequirements2 req{VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2,&dedicated};
    VkBufferMemoryRequirementsInfo2 info{VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2};
    info.buffer=b.buf;
    vkGetBufferMemoryRequirements2(ctx.device,&info,&req);
    VkMemoryDedicatedAllocateInfo dai{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
    dai.buffer=b.buf;
    // All these VkBuffers own their allocation, so dedicated allocation is
    // compatible with both required and preferred dedicated requirements.
    b.mem=alloc(req.memoryRequirements,required,preferred,
                dedicated.requiresDedicatedAllocation||dedicated.prefersDedicatedAllocation ? &dai : nullptr,&b.type);
    if(!b.mem||vkBindBufferMemory(ctx.device,b.buf,b.mem,0)!=VK_SUCCESS) {
        free_buffer(b);
        return {};
    }
    if(mapped) {
        void* p=nullptr;
        if(vkMapMemory(ctx.device,b.mem,0,VK_WHOLE_SIZE,0,&p)!=VK_SUCCESS||!p) {
            free_buffer(b);
            return {};
        }
        b.map=static_cast<uint8_t*>(p);
    }
    return b;
}

Buffer Renderer::make_buffer(uint64_t size,VkBufferUsageFlags usage,bool host,bool prefer_device) {
    const VkMemoryPropertyFlags hv=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    return make_native_buffer(size,usage,host?hv:0,
                              (!host||prefer_device)?VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT:0,host);
}

Alloc Renderer::heap_alloc(VkMemoryRequirements req, VkImage image, bool requires_dedicated, bool prefers_dedicated) {
    Alloc a;
    uint32_t type = find_memory_type(ctx, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (type == UINT32_MAX) type = find_memory_type(ctx, req.memoryTypeBits, 0);
    if (type == UINT32_MAX) return a;
    const uint64_t align = std::max<uint64_t>({req.alignment, ctx.props.limits.bufferImageGranularity, 256});
    auto dedicated = [&] {
        VkMemoryDedicatedAllocateInfo dai{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
        dai.image = image;
        a.mem = alloc(req, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &dai);
        a.size = req.size, a.offset = 0, a.block = -1;
        if (a.mem) heap.used += req.size;
        return a;
    };
    if (requires_dedicated || prefers_dedicated || req.size >= (64ull << 20)) return dedicated();
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t bi = 0; bi < heap.blocks.size(); ++bi) {
            auto& b = heap.blocks[bi];
            if (b.type != type) continue;
            // best fit: the smallest free ranges that can hold the size, until one does once aligned
            for (auto it = b.by_size.lower_bound(req.size); it != b.by_size.end(); ++it) {
                ++st.heap_scans;
                const uint64_t fo = it->second, fs = it->first;
                const uint64_t start = (fo + align - 1) & ~(align - 1);
                if (start + req.size > fo + fs) continue;
                b.remove(fo, fs);
                if (start > fo) b.add(fo, start - fo);
                if (start + req.size < fo + fs) b.add(start + req.size, fo + fs - (start + req.size));
                a.mem = b.mem, a.offset = start, a.size = req.size, a.block = int(bi);
                heap.used += req.size;
                return a;
            }
        }
        if (pass) break;
        // a new block
        Heap::Block nb;
        nb.type = type;
        for (uint64_t sz : {256ull << 20, 64ull << 20}) {
            VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            ai.allocationSize = sz;
            ai.memoryTypeIndex = type;
            if (vkAllocateMemory(ctx.device, &ai, nullptr, &nb.mem) == VK_SUCCESS) {
                nb.size = sz;
                break;
            }
            nb.mem = VK_NULL_HANDLE;
        }
        if (!nb.mem) break;
        ++st.heap_blocks_new;
        nb.add(0, nb.size);
        heap.reserved += nb.size;
        heap.blocks.push_back(std::move(nb));
    }
    return dedicated();
}

void Renderer::heap_free(Alloc& a) {
    if (!a.mem) return;
    heap.used -= a.size;
    if (a.block < 0) {
        vkFreeMemory(ctx.device, a.mem, nullptr);
    } else {
        auto& blk = heap.blocks[size_t(a.block)];
        auto& fr = blk.free;
        uint64_t off = a.offset, size = a.size;
        auto next = fr.lower_bound(off);
        if (next != fr.end() && next->first == off + size) {  // merge with the following range
            const uint64_t no = next->first, ns = next->second;
            size += ns;
            blk.remove(no, ns);
        }
        next = fr.lower_bound(off);
        if (next != fr.begin()) {  // and the preceding one
            auto prev = std::prev(next);
            if (prev->first + prev->second == off) {
                const uint64_t po = prev->first, ps = prev->second;
                off = po, size += ps;
                blk.remove(po, ps);
            }
        }
        blk.add(off, size);
    }
    a = Alloc{};
}

uint16_t Renderer::alloc_bindless_view(VkImageView v, uint8_t dim, uint8_t kind) {
    if (!v || !bindless_set) return 0;
    std::lock_guard lk(bindless_m);
    const uint32_t binding = uint32_t(dim) * 3 + uint32_t(kind);
    const uint16_t id=view_slots.acquire(binding);
    if(!id){
        if(++view_exhausted<=8)log("native renderer: sampled descriptor binding %u exhausted (%u live)",binding,view_slots.live(binding));
        return 0;
    }
    VkDescriptorImageInfo ii{VK_NULL_HANDLE, v, VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, bindless_set, binding, id, 1,
                           VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ii, nullptr, nullptr};
    vkUpdateDescriptorSets(ctx.device, 1, &w, 0, nullptr);
    return id;
}

void Renderer::free_bindless_view(uint16_t id, uint8_t dim, uint8_t kind) {
    if (!id || !bindless_set) return;
    std::lock_guard lk(bindless_m);
    const uint32_t binding = uint32_t(dim) * 3 + uint32_t(kind);
    VkDescriptorImageInfo ii{VK_NULL_HANDLE, dummy_views[binding], VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, bindless_set, binding, id, 1,
                           VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ii, nullptr, nullptr};
    vkUpdateDescriptorSets(ctx.device, 1, &w, 0, nullptr);
    view_slots.release(binding,id);
}

void Renderer::destroy_image(Image* img) {
    if (!img) return;
    img->lifetime.retire();
    for (auto& [k, v] : img->views) {
        if (v.id) free_bindless_view(v.id, v.dim, v.kind);
        if (v.view) vkDestroyImageView(ctx.device, v.view, nullptr);
    }
    img->views.clear();
    for (auto& [k, v] : img->slice_attachments)
        if (v) vkDestroyImageView(ctx.device, v, nullptr);
    img->slice_attachments.clear();
    if (img->attachment) vkDestroyImageView(ctx.device, img->attachment, nullptr);
    img->attachment = VK_NULL_HANDLE;
    if (img->image) vkDestroyImage(ctx.device, img->image, nullptr);
    img->image = VK_NULL_HANDLE;
    heap_free(img->mem);
}

void Renderer::free_buffer(Buffer& b) {
    if (b.map && b.mem) vkUnmapMemory(ctx.device, b.mem);
    if (b.buf) vkDestroyBuffer(ctx.device, b.buf, nullptr);
    if (b.mem) vkFreeMemory(ctx.device, b.mem, nullptr);
    b = Buffer{};
}

std::unique_ptr<Image> Renderer::make_image(VkFormat f, uint32_t w, uint32_t h, uint32_t d, uint32_t layers,
                                            uint32_t levels, bool cube, bool is3d, bool depth, bool stencil) {
    auto img = std::make_unique<Image>();
    img->format = f, img->w = w, img->h = h, img->d = d, img->layers = layers, img->levels = levels;
    img->cube = cube, img->is3d = is3d, img->depth = depth, img->stencil = stencil;
    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.flags = (cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0) | VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT |
                (is3d ? VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT : 0);
    ici.imageType = is3d ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    ici.format = f;
    ici.extent = {w, h, is3d ? d : 1};
    ici.mipLevels = levels;
    ici.arrayLayers = is3d ? 1 : layers;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    const bool bc = f >= VK_FORMAT_BC1_RGB_UNORM_BLOCK && f <= VK_FORMAT_BC7_SRGB_BLOCK;
    // only what this GPU supports for the format (asking for more is invalid: drivers may
    // then produce garbage)
    const VkFormatFeatureFlags ff = format_props(f).optimalTilingFeatures;
    if (depth) ici.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    else if (!bc && (ff & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT))
        ici.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT;  // (local reads)
    {
        static std::mutex lm;
        static std::unordered_set<int> told;
        const char* why = !(ff & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) ? "cannot be sampled"
                        : depth && !(ff & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) ? "cannot be a depth target"
                        : !(ff & VK_FORMAT_FEATURE_TRANSFER_DST_BIT) ? "cannot be copied to"
                        : nullptr;
        std::lock_guard lk(lm);
        if (why && told.insert(int(f)).second) log("native renderer: image format %d %s on this GPU", int(f), why);
        if (!depth && !bc && !(ff & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT) && told.insert(int(f) | 1 << 30).second)
            log("native renderer: image format %d cannot be rendered to on this GPU (textures only)", int(f));
    }
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    const uint64_t t0 = now_ns();
    if (const VkResult r = vkCreateImage(ctx.device, &ici, nullptr, &img->image); r != VK_SUCCESS) {
        static std::atomic<int> told{0};
        if (told++ < 20) log("native renderer: vkCreateImage failed (%d): format %d %ux%ux%u, %u levels, %u layers", int(r), int(f), w, h, d, levels, layers);
        return nullptr;
    }
    VkMemoryDedicatedRequirements dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
    VkMemoryRequirements2 req{VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, &dedicated};
    VkImageMemoryRequirementsInfo2 info{VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2};
    info.image = img->image;
    vkGetImageMemoryRequirements2(ctx.device, &info, &req);
    const uint64_t t1 = now_ns();
    st.t_vkimg += t1 - t0;
    img->mem = heap_alloc(req.memoryRequirements, img->image, dedicated.requiresDedicatedAllocation, dedicated.prefersDedicatedAllocation);
    st.t_heap += now_ns() - t1;
    if (!img->mem.mem) {
        static int logged = 0;
        if (logged++ < 5) log("native renderer: out of GPU memory for a %ux%u image (%.0f MiB in use)", w, h,
                              double(heap.used) / 1048576.0);
        vkDestroyImage(ctx.device, img->image, nullptr);
        return nullptr;
    }
    const uint64_t tb = now_ns();
    const VkResult bound = vkBindImageMemory(ctx.device, img->image, img->mem.mem, img->mem.offset);
    st.t_bind += now_ns() - tb;
    if (bound != VK_SUCCESS) {
        log("native renderer: vkBindImageMemory failed (%d)", int(bound));
        destroy_image(img.get());
        return nullptr;
    }
    // straight to GENERAL, where every image lives
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img->image;
    b.subresourceRange = {depth ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT | (stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0))
                                : VkImageAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT),
                          0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.imageMemoryBarrierCount = 1;
    di.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(rc().cmd, &di);
    // the attachment view waits until the image is rendered to: most images are textures, and
    // making views is slow on some drivers
    if (!bc && !is3d) img->att_aspect = b.subresourceRange.aspectMask;
    return img;
}

// The view view() would return, if it already exists; never creates one.
const ViewHandle* Renderer::existing_view(Image* img, VkImageViewType type, VkComponentMapping comp, uint32_t base_level) {
    if (img->is3d) type = VK_IMAGE_VIEW_TYPE_3D;
    if (type == VK_IMAGE_VIEW_TYPE_CUBE && (!img->cube || img->layers < 6)) type = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    if (type == VK_IMAGE_VIEW_TYPE_3D && !img->is3d) type = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    const uint64_t key = mix(mix(mix(type, uint64_t(comp.r) | uint64_t(comp.g) << 8 | uint64_t(comp.b) << 16 |
                                               uint64_t(comp.a) << 24),
                                 base_level),
                             uint64_t(false) | uint64_t(false) << 1);
    const auto it = img->views.find(key);
    return it != img->views.end() ? &it->second : nullptr;
}

ViewHandle Renderer::view(Image* img, VkImageViewType type, VkComponentMapping comp, uint32_t base_level,
                          bool depth_aspect, bool stencil_aspect) {
    if (img->is3d) type = VK_IMAGE_VIEW_TYPE_3D;
    if (type == VK_IMAGE_VIEW_TYPE_CUBE && (!img->cube || img->layers < 6)) type = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    if (type == VK_IMAGE_VIEW_TYPE_3D && !img->is3d) type = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    const uint64_t key = mix(mix(mix(type, uint64_t(comp.r) | uint64_t(comp.g) << 8 | uint64_t(comp.b) << 16 |
                                               uint64_t(comp.a) << 24),
                                 base_level),
                             uint64_t(depth_aspect) | uint64_t(stencil_aspect) << 1);
    auto it = img->views.find(key);
    if (it != img->views.end()) return it->second;
    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = img->image;
    vci.viewType = type;
    vci.format = img->format;
    vci.components = img->depth ? VkComponentMapping{} : comp;
    const uint32_t lvl = std::min(base_level, img->levels - 1);
    vci.subresourceRange = {stencil_aspect ? VkImageAspectFlags(VK_IMAGE_ASPECT_STENCIL_BIT)
                            : img->depth   ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT)
                                           : VkImageAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT),
                            lvl, img->levels - lvl, 0,
                            type == VK_IMAGE_VIEW_TYPE_CUBE ? 6u
                            : type == VK_IMAGE_VIEW_TYPE_2D || type == VK_IMAGE_VIEW_TYPE_3D ? 1u
                                                                                            : img->layers};
    VkImageView v = VK_NULL_HANDLE;
    const VkResult view_result = vkCreateImageView(ctx.device, &vci, nullptr, &v);
    const uint8_t dim = type == VK_IMAGE_VIEW_TYPE_2D       ? uint8_t(gcn::TexDim::Tex2D)
                      : type == VK_IMAGE_VIEW_TYPE_2D_ARRAY ? uint8_t(gcn::TexDim::Tex2DArray)
                      : type == VK_IMAGE_VIEW_TYPE_3D       ? uint8_t(gcn::TexDim::Tex3D)
                                                            : uint8_t(gcn::TexDim::Cube);
    const uint8_t kind = stencil_aspect ? 1u
                       : img->depth     ? 0u
                       : is_int_format(img->format) ? (is_sint_format(img->format) ? 2u : 1u)
                                                    : 0u;
    const bool filterable = !stencil_aspect && (format_props(img->format).optimalTilingFeatures &
                                                VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0;
    if (view_result != VK_SUCCESS || !v) {
        if (++view_create_failed <= 32) log("native renderer: sampled view creation failed (%d), format %d, type %d, mip %u",
            int(view_result), int(img->format), int(type), base_level);
        return {dummy_views[uint32_t(dim) * 3 + kind], 0, dim, kind, kind == 0};
    }
    const uint16_t id = alloc_bindless_view(v, dim, kind);
    if (!id) {
        vkDestroyImageView(ctx.device, v, nullptr);
        return {dummy_views[uint32_t(dim) * 3 + kind], 0, dim, kind, kind == 0};
    }
    ViewHandle vh{v, id, dim, kind, filterable};
    img->views[key] = vh;
    return vh;
}

// The ring is circular in absolute positions: an allocation may reuse space once every
// submission recorded before it reached that space has completed.
uint64_t Renderer::ring_alloc(uint64_t size, uint64_t align) {
    const uint64_t R = ring.size;
    if (size > R / 2 || rc().cur == UINT32_MAX) return UINT64_MAX;
    uint64_t off = ring_head % R;
    uint64_t p = (off + align - 1) & ~(align - 1);
    if (p + size > R) {  // wrap to the start
        ring_head += R - off;
        off = 0, p = 0;
    }
    const uint64_t end = ring_head - off + p + size;
    // (the oldest allocation still in use only moves forward: a slot begun later starts at the head)
    while (end > ring_oldest + R) {
        ring_oldest = oldest_ring();
        if (end <= ring_oldest + R) break;
        if (inflight.empty() && up_rec.cur != UINT32_MAX && tr != &up_rec) {
            Recorder* const p = tr;
            tr = &up_rec;
            submit();
            tr = p;
        }
        if (inflight.empty()) return UINT64_MAX;  // the recordings in progress need more than the ring
        retire_one();
    }
    ring_head = end;
    st.ring_peak = std::max(st.ring_peak, ring_head - ring_oldest);
    return p;
}


uint64_t Renderer::rec_ring(Rec& r, uint64_t size, uint64_t align) {
    if (!r.parallel) return ring_alloc(size, align);
    uint64_t p = (r.chunk_pos + align - 1) & ~(align - 1);
    if (p + size > r.chunk_end) {
        // A secondary containing a handful of changed constants needs KiB,
        // not a dedicated MiB. Grow only after actually filling a chunk.
        const uint64_t chunk=r.chunk_reserved ? (256ull<<10) : (64ull<<10);
        const uint64_t want = std::max(chunk, size + align);
        // The ring's state (head, oldest, the submissions it waits on) belongs to the renderer's lock, as
        // for every other caller of ring_alloc (the loader's uploads, the engine-thread lists' set-up, the
        // submitting thread). A list's draws run without it, so it is taken here for the chunk.
        uint64_t c;
        {
            std::lock_guard lk(m);
            c = ring_alloc(want, 256);
        }
        if (c == UINT64_MAX) return UINT64_MAX;
        r.chunk_pos = c, r.chunk_end = c + want;
        r.chunk_reserved+=want;
        p = (r.chunk_pos + align - 1) & ~(align - 1);
    }
    r.chunk_pos = p + size;
    r.chunk_payload+=size;
    return p;
}

void Renderer::barrier() {
    VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    mb.srcStageMask = mb.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    mb.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = 1;
    di.pMemoryBarriers = &mb;
    vkCmdPipelineBarrier2(rc().cmd, &di);
    rc().pending_uploads.clear(); // the full dependency also covers transfer writes
    rc().since_barrier = rc().outside_work = false;
    rc().unflushed.clear(), rc().flush_due.clear(), rc().full_due = false;
    rc().att_written.clear();
}

// Native image upload dependencies are batched by image. A steady-state
// preparation pass with no uploads emits no extra GPU barrier. Keep the
// broader pass/submission barriers until the remaining shader and readback
// hazards have been reconstructed.
void Renderer::before_upload(Image* img) {
    order_attachments(&img, 1);  // (an image a pass of this command buffer rendered: that first)
    auto& pending = rc().pending_uploads;
    if (std::find(pending.begin(), pending.end(), img) != pending.end())
        flush_uploads(); // same image written again: order the two transfers
    pending.push_back(img);
}

void Renderer::flush_uploads() {
    auto& pending = rc().pending_uploads;
    if (pending.empty()) return;
    std::vector<VkImageMemoryBarrier2> barriers;
    barriers.reserve(pending.size());
    for (Image* img : pending) {
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        b.oldLayout = b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = img->image;
        const VkImageAspectFlags aspects = img->depth ?
            VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT | (img->stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0)) :
            VK_IMAGE_ASPECT_COLOR_BIT;
        b.subresourceRange = {aspects, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
        barriers.push_back(b);
    }
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.imageMemoryBarrierCount = uint32_t(barriers.size());
    di.pImageMemoryBarriers = barriers.data();
    vkCmdPipelineBarrier2(rc().cmd, &di);
    pending.clear();
}

// Gnm RenderTarget: CB_COLOR_BASE, PITCH, SLICE, VIEW, INFO, ATTRIB, packed size, CMASK...
// Colour target for one binding. A binding names its target by the register words the engine's
// record fill made (record_filled): the record's image. The display buffers the video-out
// registration declared (sceVideoOutRegisterBuffers) are the other targets the engine binds; they get
// their image at their first binding. Anything else has no owner: a blocker, logged, not rendered.
Image* Renderer::color_target(const uint32_t* c, bool bind) {
    const uint64_t base = uint64_t(c[0]) << 8;
    const uint32_t format = (c[4] >> 2) & 0x1F, number = (c[4] >> 8) & 7, swap = (c[4] >> 11) & 3;
    if (!base || !format) return nullptr;
    const uint32_t w = c[6] & 0xFFFF, h = c[6] >> 16;
    if (!w || !h) return nullptr;
    VkFormat f = fmt::vk_format(fmt::color_to_data_format(format), cb_number_to_nfmt(number));
    if (f == VK_FORMAT_UNDEFINED) return nullptr;
    const uint32_t slice = c[3] & 0x7FF, slice_max = (c[3] >> 13) & 0x7FF;
    Image* img = nullptr;
    if (from_record) img = make_color_target(c, base, f, w, h, swap);
    else {
        auto it = rec_targets.find(reg_key(c, false));
        if (it != rec_targets.end()) img = it->second, ++binds_by_record;
        else if (Image** d = display_target(base)) {
            if (!*d) {
                from_record = true;
                *d = make_color_target(c, base, f, w, h, swap);
                from_record = false;
            }
            img = *d, ++binds_display;
        }
        if (!img || slice_max >= img->d) {
            ++binds_unrecorded;
            static int told = 0;
            if (told++ < 16)
                log("native renderer: BLOCKER: colour target %llx %ux%u format %d slices %u..%u has no record image (%s)",
                    (unsigned long long)base, w, h, int(f), slice, slice_max, img ? "slice beyond the record's" : "no record filled these words");
            return nullptr;
        }
    }
    if (!img) return nullptr;
    target_bases.insert(base);
    if(bind){
        if(img->swap!=swap){img->swap=swap;++target_views_gen;}
        if(!img->bound){
            img->bound=true,++target_views_gen;
        }
        set_base(target_by_base,base,img);
        img->last_used=rc().submit_no;
    }
    if (bind) img->bind_slice = std::min(slice, img->d - 1);  // (the slice this binding renders)
    img->tile_mode = c[5] & 0x1F, img->pitch = ((c[1] & 0x7FF) + 1) * 8;
    img->bpp = fmt::data_format(fmt::color_to_data_format(format)).bpp;
    const bool layered = img->d > 1;
    // rendered to (once a frame): remember the memory's version (see target_current)
    if (bind && !layered && img->tv_frame != st.frames + 1 && uint64_t(w) * h <= 512 * 512 && img->bpp) {
        img->tv_frame = st.frames + 1;
        if (!img->tv_size) {
            tiling::Surface sf;
            sf.tile_mode = img->tile_mode, sf.bpp = img->bpp, sf.width = w, sf.height = h, sf.pitch = img->pitch;
            tiling::layout(sf);
            img->tv_size = sf.total_size;
        }
        img->tv_version = guest_region_extent(base) >= img->tv_size ? mem_watch(base, img->tv_size) : ~0ull;
        dyn_targets.insert(base);
    }
    return img;
}
Image** Renderer::display_target(uint64_t base) {
    std::lock_guard dl(display_m);
    for (auto& d : displays) if (d.base && d.base == base) return &d.img;
    return nullptr;
}
void Renderer::display_buffers(int start, const uint64_t* bases, int n) {
    std::lock_guard dl(display_m);
    for (int i = 0; i < n && start + i < int(std::size(displays)); ++i)
        if (displays[start + i].base != bases[i]) displays[start + i] = {bases[i], nullptr};
}

// A colour target's image, made at the engine's record fill (or a display buffer's first binding):
// one image per surface (address, format, size), layered when the record renders slices.
Image* Renderer::make_color_target(const uint32_t* c, uint64_t base, VkFormat f, uint32_t w, uint32_t h, uint32_t swap) {
    const uint32_t slice_max = (c[3] >> 13) & 0x7FF;
    // A binding of slice 0 alone (SLICE_MAX 0) of a surface that is layered is that slice of the
    // layered image: the memory is the same, and the engine's record makes it layered up front.
    const bool layered = slice_max > 0 || targets.count(mix(mix(mix(mix(base, f), w), h), true)) != 0;
    const uint64_t key = mix(mix(mix(mix(base, f), w), h), layered);
    auto it = targets.find(key);
    Image* img = it != targets.end() ? it->second.get() : nullptr;
    if (!img || (layered && img->d <= slice_max)) {
        const uint32_t depth = layered ? std::max(slice_max + 1, std::min(w, 64u)) : 1;
        const UpSlot up = to_upload_slot();
        auto n = make_image(f, w, h, depth, 1, 1, false, layered, false, false);
        if (!n) return nullptr;
        {  // new images hold undefined data (garbage on most GPUs): start from zero
            VkClearColorValue zero{};
            VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            before_upload(n.get());
            vkCmdClearColorImage(rc().cmd, n->image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &r);
        }
        n->base = base, n->swap = swap;
        img = n.get();
        if (auto old = targets.find(key); old != targets.end()) {
            auto& v = images_by_base[base];
            v.erase(std::remove(v.begin(), v.end(), old->second.get()), v.end());
            retired.push_back(std::move(old->second));
        }
        images_by_base[base].push_back(n.get());
        ++target_views_gen;
        (++targets_gen, ++gen_why[2]);
        targets[key] = std::move(n);
        ++st.targets;
    }
    return img;
}
VkImageView Renderer::attachment_view(Image* img) {
    if (!img->is3d) {
        if (!img->attachment && img->att_aspect) {
            VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vci.image = img->image;
            vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
            vci.format = img->format;
            vci.subresourceRange = {img->att_aspect, 0, 1, 0, 1};
            const uint64_t tv = now_ns();
            vkCreateImageView(ctx.device, &vci, nullptr, &img->attachment);
            st.t_view += now_ns() - tv;
        }
        return img->attachment;
    }
    const uint64_t key = img->bind_slice;
    auto it = img->slice_attachments.find(key);
    if (it != img->slice_attachments.end()) return it->second;
    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = img->image;
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vci.format = img->format;
    vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, img->bind_slice, 1};
    VkImageView v = VK_NULL_HANDLE;
    vkCreateImageView(ctx.device, &vci, nullptr, &v);
    img->slice_attachments[key] = v;
    return v;
}

// Gnm DepthRenderTarget: Z_INFO, STENCIL_INFO, Z_READ_BASE, STENCIL_READ_BASE, Z_WRITE_BASE,
// STENCIL_WRITE_BASE, DEPTH_SIZE, DEPTH_SLICE, DEPTH_VIEW, HTILE_DATA_BASE, HTILE_SURFACE,
// DEPTH_INFO, packed size
Image* Renderer::depth_target(const uint32_t* d, bool bind) {
    const uint32_t zfmt = d[0] & 3, sfmt = d[1] & 1;
    const uint64_t base = uint64_t(d[4]) << 8;
    if (!zfmt || !base) return nullptr;
    const uint32_t w = d[12] & 0xFFFF, h = d[12] >> 16;
    if (!w || !h) return nullptr;
    const VkFormat f = sfmt ? VK_FORMAT_D32_SFLOAT_S8_UINT : zfmt == 1 ? VK_FORMAT_D16_UNORM : VK_FORMAT_D32_SFLOAT;
    if (!from_record) {
        auto rit = rec_targets.find(reg_key(d, true));
        if (rit == rec_targets.end()) {
            ++binds_unrecorded;
            static int told = 0;
            if (told++ < 16)
                log("native renderer: BLOCKER: depth target %llx %ux%u has no record image (no record filled these words)",
                    (unsigned long long)base, w, h);
            return nullptr;
        }
        ++binds_by_record;
        return bind_depth(d, rit->second, bind);
    }
    const uint64_t key = mix(mix(mix(base, f), w), h);
    auto it = targets.find(key);
    Image* img;
    if (it != targets.end()) img = it->second.get();
    else {
        const UpSlot up = to_upload_slot();
        auto n = make_image(f, w, h, 1, 1, 1, false, false, true, sfmt != 0);
        if (!n) return nullptr;
        {
            VkClearDepthStencilValue z{0.0f, 0};
            VkImageSubresourceRange r{VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT | (sfmt ? VK_IMAGE_ASPECT_STENCIL_BIT : 0)), 0, 1, 0, 1};
            before_upload(n.get());
            vkCmdClearDepthStencilImage(rc().cmd, n->image, VK_IMAGE_LAYOUT_GENERAL, &z, 1, &r);
        }
        n->base = base;
        img = n.get();
        images_by_base[base].push_back(img);
        ++target_views_gen;
        (++targets_gen, ++gen_why[3]);
        targets[key] = std::move(n);
        ++st.targets;
    }
    return bind_depth(d, img, bind);
}

// The per-binding state of a depth target (its read address, the stencil plane's addresses).
Image* Renderer::bind_depth(const uint32_t* d, Image* img, bool bind) {
    const uint64_t base = uint64_t(d[4]) << 8;
    const uint32_t w = d[12] & 0xFFFF, h = d[12] >> 16, sfmt = d[1] & 1;
    const uint64_t read_base = uint64_t(d[2]) << 8;  // Z_READ_BASE
    target_bases.insert(base), target_bases.insert(read_base);
    if(bind&&!img->bound)img->bound=true,++target_views_gen;
    if(bind)set_base(target_by_base,base,img);
    if(bind&&read_base)set_base(target_by_base,read_base,img);
    if (sfmt)  // the stencil plane lives at its own address; shaders read it as an 8-bit texture
        for (const uint64_t sb : {uint64_t(d[3]) << 8, uint64_t(d[5]) << 8})
            if (sb && sb != base) {
                target_bases.insert(sb);
                if(bind)set_base(stencil_by_base,sb,img);
                static std::unordered_set<uint64_t> told;
                if (told.size() < 32 && told.insert(sb).second)
                    log("native renderer: depth target %llx %ux%u has its stencil at %llx", (unsigned long long)base, w, h,
                        (unsigned long long)sb);
            }
    if(bind)img->last_used=rc().submit_no;
    return img;
}


// A texture that is no engine resource: memory the CPU writes (the dynamic-texture slots, UI and
// font pages) or a render target sampled through a T# whose surface the renderer has no image
// for. Engine textures never come here; they are owned by their engine object (native_texture_*).
// The image is keyed by its descriptor and reloaded when its memory changes.
// An engine function wrote the texture's memory (the glyph cache's upload): its image is copied now, at the
// write, in the upload slot that goes before every list submitted from here on. The engine buffers these
// textures per frame itself (as for the console's GPU, which reads the memory when it runs the list).
void Renderer::texture_written(const uint32_t* t) {
    std::lock_guard lk(m);
    Recorder* const prev = tr;
    tr = &up_rec;
    up_rec.lr = true;
    if (up_rec.cur == UINT32_MAX) up_rec.submit_no = submit_seq.load(), begin_record();
    if (up_rec.cur != UINT32_MAX) {
        if (auto it = textures.find(tex_key(t, 0)); it != textures.end() && it->second) it->second->stale = true;
        if (Image* img = upload_texture(t)) img->written_at_source = true;
        flush_uploads();
    }
    tr = prev;
    ++source_writes;
}

Image* Renderer::upload_texture(const uint32_t* t) {
    const uint64_t t_in = now_ns();
    struct LoadTimer {
        Renderer* r;
        uint64_t t0;
        ~LoadTimer() { r->st.t_tex_load += now_ns() - t0; }
    };
    const auto key = tex_key(t, 0);
    ++st.tex_checks;
    const auto ts = fmt::decode_tsharp(t);
    const auto fi = fmt::data_format(ts.dfmt);
    const VkFormat f = fmt::vk_format(ts.dfmt, ts.nfmt);
    if (f == VK_FORMAT_UNDEFINED || !fi.bpp || fi.bpp == 96 || !ts.base || ts.width > 16384 || ts.height > 16384) return nullptr;
    const bool is3d = ts.type == 10, cube = ts.type == 11;
    uint32_t layers = (ts.type == 13 || ts.type == 12 || cube) ? ts.last_array + 1 : 1;
    if (cube) layers = std::max(6u, layers - layers % 6);
    tiling::Surface sf;
    sf.tile_mode=ts.tiling;sf.bpp=fi.bpp;sf.block=fi.block;sf.pow2=ts.pow2;
    sf.width=ts.width;sf.height=ts.height;sf.pitch=ts.pitch;
    sf.depth=is3d?ts.depth:1;sf.layers=layers;
    sf.stored_layers=cube?ts.depth*6u:(ts.type==12||ts.type==13)?ts.depth:1u;
    sf.levels=std::min(ts.last_level+1,tiling::kMaxMips);
    tiling::layout(sf);
    if(opt.compare_layout&&!rc().lr)opt.compare_layout(t,sf);
    const uint32_t full_w=ts.width, full_h=ts.height, full_d=is3d?ts.depth:1, full_levels=sf.levels;
    const uint64_t cur_bytes=sf.total_size;
    if(!guest_readable_range(ts.base,cur_bytes)){
        ++texture_range_rejects;
        return nullptr;
    }

    std::unique_ptr<Image> prev;
    auto it = textures.find(key);
    bool found = it != textures.end();
    if (found && !it->second) { textures.erase(it); found = false; }
    if (found && it->second->stale) {
        prev = std::move(it->second);
        prev->stale = false;
        textures.erase(it), found = false;
        ++st.tex_reloads;
    }
    if (found) {
        Image* img = it->second.get();
        img->last_used = rc().submit_no;
        img->last_frame = st.frames;
        if (st.unreg_tex.size() < 100000) st.unreg_tex[TextureKeyHash{}(key)] = uint64_t(img->w) * img->h * std::max(1u, img->bpp / 8);
        if (img->written_at_source || img->checked == rc().submit_no || !img->src_size) {
            st.t_tex_hit += now_ns() - t_in;
            return img;
        }
        uint64_t v = mem_version(img->src_addr, img->src_size);
        if (v == img->version) {
            img->checked = rc().submit_no;
            st.t_tex_hit += now_ns() - t_in;
            return img;
        }
        if (v == ~0ull) ++st.tex_unwatched;
        prev = std::move(it->second);
        textures.erase(it);
        ++st.tex_reloads;
    }

    LoadTimer load_timer{this, t_in};
    if (st.unreg_tex.size() < 100000) st.unreg_tex[TextureKeyHash{}(key)] = uint64_t(ts.width) * ts.height;

    // The tiled source is copied first: the memory can be rewritten while it is detiled.
    static thread_local std::vector<uint8_t> source;
    MappingSpans spans;
    if (cur_bytes > (512ull << 20) || !guest_capture_read_spans(ts.base, cur_bytes, spans)) { ++texture_range_rejects; return nullptr; }
    source.resize(cur_bytes);
    if (!guest_copy_current_spans(ts.base, cur_bytes, spans, source.data())) { ++texture_range_rejects; return nullptr; }

    std::unique_ptr<Image> img;
    bool in_place = false;  // (the same image and views: per-thread view caches stay valid)
    if (prev && prev->format == f && prev->w == full_w && prev->h == full_h && prev->d == full_d &&
        prev->layers == layers && prev->levels == full_levels && prev->cube == cube && prev->is3d == is3d) {
        img = std::move(prev);
        img->lifetime.retire(); // reused storage no longer proves prior contents
        img->torn = 0;
        in_place = true;
        ++st.tex_inplace;
    } else {
        const uint64_t tm = now_ns();
        img = make_image(f, full_w, full_h, full_d, layers, full_levels, cube, is3d, false, false);
        st.t_mkimg += now_ns() - tm;
    }
    if (!img) {
        if (prev) bury(std::move(prev));
        return nullptr;
    }

    bool ok = false;
    {
        uint64_t total = 0;
        std::vector<uint64_t> sizes(full_levels), level_off(full_levels);
        for (uint32_t k = 0; k < full_levels; ++k) {
            const uint32_t mw = std::max(1u, full_w >> k), mh = std::max(1u, full_h >> k);
            const uint32_t ew = fi.block ? (mw + 3) / 4 : mw, eh = fi.block ? (mh + 3) / 4 : mh;
            sizes[k] = uint64_t(ew) * eh * (fi.bpp / 8) * std::max(1u, is3d ? std::max(1u, full_d >> k) : layers);
            level_off[k] = total;
            total += (sizes[k] + 15) & ~15ull;
        }
        Buffer sb;
        const bool prefer_own = (ring_head - ring_oldest) + total > (ring.size / 2);
        uint64_t base_off = prefer_own ? UINT64_MAX : ring_alloc(std::max<uint64_t>(total, 16), 256);
        const bool own = base_off == UINT64_MAX;
        if (!own) sb = ring, sb.map = ring.map + base_off;
        else sb = make_buffer(std::max<uint64_t>(total, 16), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true), base_off = 0;
        if (sb.map) {
            const uint64_t td = now_ns();
            const uint32_t missing = full_levels > 1 ? first_missing_mip(ts, fi, sf, is3d, source.data()) : full_levels;
            if (missing < full_levels) {
                static thread_local std::vector<uint8_t> scratch;
                scratch.resize(total);
                for (uint32_t k = 0; k < missing; ++k) tiling::detile(sf, k, source.data(), scratch.data() + level_off[k]);
                fill_missing_mips(missing, scratch.data(), level_off, sizes, ts, fi, sf, is3d);
                std::memcpy(sb.map, scratch.data(), total);
            } else {
                for (uint32_t k = 0; k < full_levels; ++k) tiling::detile(sf, k, source.data(), sb.map + level_off[k]);
            }
            st.t_detile += now_ns() - td;
            std::vector<VkBufferImageCopy> regions(full_levels);
            for (uint32_t k = 0; k < full_levels; ++k) {
                VkBufferImageCopy& r = regions[k];
                r.bufferOffset = base_off + level_off[k];
                r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, k, 0, is3d ? 1u : layers};
                r.imageExtent = {std::max(1u, full_w >> k), std::max(1u, full_h >> k), is3d ? std::max(1u, full_d >> k) : 1u};
            }
            before_upload(img.get());
            vkCmdCopyBufferToImage(rc().cmd, sb.buf, img->image, VK_IMAGE_LAYOUT_GENERAL, full_levels, regions.data());
            if (own) subs[rc().cur].staging.push_back(sb);
            st.bytes_tex += total;
            ok = true;
        }
    }
    if (ok) {
        const uint64_t tw = now_ns();
        img->version = mem_watch(ts.base, sf.total_size);
        img->content = hash_bytes(source.data(), sf.total_size);
        st.t_watch += now_ns() - tw;
        if (img->version != ~0ull) img->src_addr = ts.base, img->src_size = sf.total_size, img->checked = rc().submit_no;
    }

    if (prev) bury(std::move(prev));
    if (!ok) {
        ++texture_upload_failures;
        bury(std::move(img));
        textures.erase(key);
        ++views_gen;
        return nullptr;
    }
    Image* out = img.get();
    out->last_used = rc().submit_no;
    out->last_frame = st.frames;
    ++st.textures;
    textures[key] = std::move(img);
    if (!in_place) ++views_gen;
    return out;
}

// Mip levels the game never wrote (all zero) while level 0 has data: the console fills them on
// the GPU (the 256x256 environment cube maps have only level 0 in memory), so sampling a
// coarser level here read black - the speckled snow, whose sparkle cube is blended by LOD.
// Rebuild them from the level above: 2x2 averages for 8-bit RGBA, every other block for BCn
// (point-sampled, but the right colours), every other texel otherwise.
// The first mip level the game never wrote (all zero) while level 0 has data, or sf.levels.
// Read from guest memory (the tiled bytes): a few spread samples per level decide quickly that
// a level has data; only levels whose samples are all zero are scanned in full (small ones) or
// taken as unwritten (large ones).
uint32_t Renderer::first_missing_mip(const fmt::TSharp& ts, const fmt::FormatInfo& fi, const tiling::Surface& sf, bool is3d, const uint8_t* source) {
    if (sf.levels < 2 || is3d || !fi.bpp || fi.bpp % 8) return sf.levels;
    auto zero = [](const uint8_t* p, uint64_t n) {
        uint64_t acc = 0, i = 0;
        for (; i + 8 <= n; i += 8) {
            uint64_t v;
            std::memcpy(&v, p + i, 8);
            acc |= v;
        }
        for (; i < n; ++i) acc |= p[i];
        return acc == 0;
    };
    auto level_zero = [&](const uint8_t* p, uint64_t n) {
        if (n <= 4096) return zero(p, n);
        constexpr uint64_t kSamples = 32, kSpan = 64;
        for (uint64_t k = 0; k < kSamples; ++k) {
            const uint64_t at = (n - kSpan) * k / (kSamples - 1);
            if (!zero(p + at, kSpan)) return false;
        }
        // Sparse valid mip data can miss every probe. Never synthesize
        // a replacement mip solely because the sampled bytes are zero.
        return zero(p,n);
    };
    const uint8_t* guest = source ? source : reinterpret_cast<const uint8_t*>(ts.base);
    if (level_zero(guest + sf.mips[0].offset, sf.mips[0].size)) return sf.levels;
    for (uint32_t lv = 1; lv < sf.levels; ++lv)
        if (level_zero(guest + sf.mips[lv].offset, sf.mips[lv].size)) return lv;
    return sf.levels;
}

// Mip levels the game never wrote (all zero) while level 0 has data: the console fills them on
// the GPU (the 256x256 environment cube maps have only level 0 in memory), so sampling a
// coarser level here read black - the speckled snow, whose sparkle cube is blended by LOD.
// Rebuild levels first.. from the level above (in cached memory): 2x2 averages for 8-bit RGBA,
// every other block for BCn (point-sampled, but the right colours), every other texel otherwise.
void Renderer::fill_missing_mips(uint32_t first, uint8_t* staging, const std::vector<uint64_t>& off, const std::vector<uint64_t>& sizes,
                                 const fmt::TSharp& ts, const fmt::FormatInfo& fi, const tiling::Surface& sf, bool is3d) {
    if (first < 1 || first >= sf.levels) return;
    const uint32_t bs = fi.bpp / 8;
    const bool rgba8 = !fi.block && fi.bpp == 32;
    for (uint32_t lv = first; lv < sf.levels; ++lv) {
        const uint32_t sw = std::max(1u, ts.width >> (lv - 1)), sh = std::max(1u, ts.height >> (lv - 1));
        const uint32_t dw = std::max(1u, ts.width >> lv), dh = std::max(1u, ts.height >> lv);
        const uint32_t sew = fi.block ? (sw + 3) / 4 : sw, seh = fi.block ? (sh + 3) / 4 : sh;
        const uint32_t dew = fi.block ? (dw + 3) / 4 : dw, deh = fi.block ? (dh + 3) / 4 : dh;
        for (uint32_t layer = 0; layer < sf.layers; ++layer) {
            const uint8_t* src = staging + off[lv - 1] + uint64_t(layer) * sew * seh * bs;
            uint8_t* dst = staging + off[lv] + uint64_t(layer) * dew * deh * bs;
            for (uint32_t y = 0; y < deh; ++y)
                for (uint32_t x = 0; x < dew; ++x) {
                    const uint32_t x0 = std::min(2 * x, sew - 1), y0 = std::min(2 * y, seh - 1);
                    uint8_t* d = dst + (uint64_t(y) * dew + x) * bs;
                    if (rgba8) {
                        const uint32_t x1 = std::min(x0 + 1, sew - 1), y1 = std::min(y0 + 1, seh - 1);
                        const uint8_t* a = src + (uint64_t(y0) * sew + x0) * 4;
                        const uint8_t* b = src + (uint64_t(y0) * sew + x1) * 4;
                        const uint8_t* c = src + (uint64_t(y1) * sew + x0) * 4;
                        const uint8_t* e = src + (uint64_t(y1) * sew + x1) * 4;
                        for (int k = 0; k < 4; ++k) d[k] = uint8_t((a[k] + b[k] + c[k] + e[k] + 2) / 4);
                    } else {
                        std::memcpy(d, src + (uint64_t(y0) * sew + x0) * bs, bs);
                    }
                }
        }
    }
    ++st.mips_filled;
}

// ---------------------------------------------------------------------------- geometry cache
bool Renderer::geo_alloc(uint64_t size, int& block, uint64_t& off, bool device_local) {
    std::lock_guard lk(geo_block_m);
    size = (size + 255) & ~255ull;
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t b = 0; b < geo_blocks.size(); ++b)
            if (geo_blocks[b].device_local == device_local)
            for (auto it = geo_blocks[b].free.begin(); it != geo_blocks[b].free.end(); ++it)
                if (it->second >= size) {
                    block = int(b), off = it->first;
                    const uint64_t rest = it->second - size;
                    geo_blocks[b].free.erase(it);
                    if (rest) geo_blocks[b].free[off + size] = rest;
                    geo_bytes += size;
                    if (lt_on) {
                        std::lock_guard l(lt_m);
                        if (lt_live.size() <= b) lt_live.resize(b + 1);
                        lt_live[b][off] = size;
                    }
                    return true;
                }
        static const size_t max_blocks = [] {
            const char* v = std::getenv("D1_NG_GEO_MB");  // geometry cache budget (default 1 GiB)
            return size_t(std::max<long long>(1, (v ? std::atoll(v) : 1024) / 64));
        }();
        if (geo_blocks.capacity() < max_blocks) geo_blocks.reserve(max_blocks);  // (first call, before any reader)
        if (pass || geo_blocks.size() >= max_blocks) return false;
        // Preserve at least half of the budget for CPU-written/dynamic geometry.
        // The device-local pool does not consume a BAR mapping.
        if (device_local && size_t(std::count_if(geo_blocks.begin(), geo_blocks.end(),
                [](const GeoBlock& b) { return b.device_local; })) >= max_blocks / 2) return false;
        GeoBlock nb;
        nb.device_local = device_local;
        constexpr VkBufferUsageFlags usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        if (device_local)
            nb.buf = make_native_buffer(64ull << 20, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, false);
        else
            nb.buf = make_buffer(64ull << 20, usage, true, true);
        if (!nb.buf.buf || (!device_local && !nb.buf.map)) return false;
        nb.free[0] = nb.buf.size;
        geo_blocks.push_back(std::move(nb));
        geo_published.store(geo_blocks.size(), std::memory_order_release);
    }
    return false;
}

// New memory for an engine-written vertex buffer (see DynamicBuffer): at its creation, then at each lock.
void* Renderer::dynamic_buffer_memory(uint64_t obj, uint64_t bytes) {
    if (!bytes) return nullptr;
    int block = -1;
    uint64_t off = 0;
    if (!geo_alloc(bytes, block, off, false)) {
        if (dyn_failed++ < 10)
            log("native renderer: BLOCKER: no host-visible geometry memory left for an engine-written vertex buffer (%llu bytes); "
                "it keeps its current memory", (unsigned long long)bytes);
        return nullptr;
    }
    {
        std::unique_lock w(nbuf_mu);
        DynamicBuffer& e = dyn[obj];
        if (e.block >= 0) geo_free_later(e.block, e.off, e.size);
        e = DynamicBuffer{block, off, bytes, 0, nbuf_sweeps.load(std::memory_order_relaxed)};
    }
    // (a live draw keeps its streams' addresses: they are read again after this)
    nbuf_gen.fetch_add(1, std::memory_order_release);
    ++dyn_allocs;
    dyn_bytes += bytes;
    return geo_blocks[size_t(block)].buf.map + off;
}

// The geometry block and offset of an address in engine-written vertex memory.
bool Renderer::dynamic_at(uint64_t address, Draw::NativeGeometry& out) const {
    const size_t n = geo_published.load(std::memory_order_acquire);
    for (size_t b = 0; b < n; ++b) {
        const GeoBlock& g = geo_blocks[b];
        if (g.device_local || !g.buf.map) continue;
        const uint64_t at = uint64_t(g.buf.map);
        if (address >= at && address < at + g.buf.size) {
            out = {uint64_t(g.buf.buf), address - at};
            return true;
        }
    }
    return false;
}

void Renderer::lt_ref(VkBuffer b, uint64_t offset) {
    if (!lt_on || !b || rc().cur == UINT32_MAX) return;
    int block = -1;
    for (size_t i = 0; i < geo_blocks.size(); ++i)
        if (geo_blocks[i].buf.buf == b) { block = int(i); break; }
    if (block < 0) return;  // (not a geometry block: the ring, inline data)
    std::lock_guard l(lt_m);
    ++lt_refs_n;
    const auto& live = lt_live.size() > size_t(block) ? lt_live[size_t(block)] : std::map<uint64_t, uint64_t>{};
    auto it = live.upper_bound(offset);
    if (it == live.begin() || (--it, offset >= it->first + it->second)) {
        if (lt_stale++ < 20)
            log("native renderer: LIFETIME: a draw binds geometry block %d offset %#llx, which is not allocated (freed or never)",
                block, (unsigned long long)offset);
        return;
    }
    subs[rc().cur].lt_refs.push_back(uint64_t(block) << 40 | it->first);
}

void Renderer::geo_free_now(int block, uint64_t off, uint64_t size) {
    if (lt_on) {
        std::lock_guard l(lt_m);
        if (lt_live.size() > size_t(block)) lt_live[size_t(block)].erase(off);
        const uint64_t key = uint64_t(block) << 40 | off;
        for (size_t i = 0; i < subs.size(); ++i) {
            const Sub& sb = subs[i];
            if (sb.state == Sub::Idle) continue;
            if (std::find(sb.lt_refs.begin(), sb.lt_refs.end(), key) != sb.lt_refs.end() && lt_early++ < 20)
                log("native renderer: LIFETIME: geometry block %d offset %#llx freed while submission slot %zu (state %d, recording %llu) still uses it",
                    block, (unsigned long long)off, i, int(sb.state), (unsigned long long)sb.submit_no);
        }
    }
    std::lock_guard lk(geo_block_m);
    size = (size + 255) & ~255ull;
    geo_bytes -= size;
    auto& fr = geo_blocks[size_t(block)].free;
    auto next = fr.lower_bound(off);
    if (next != fr.end() && next->first == off + size) {
        size += next->second;
        next = fr.erase(next);
    }
    if (next != fr.begin()) {
        auto prev = std::prev(next);
        if (prev->first + prev->second == off) {
            off = prev->first, size += prev->second;
            fr.erase(prev);
        }
    }
    fr[off] = size;
}

// After the submissions that may read the region have completed.
void Renderer::geo_free_later(int block, uint64_t off, uint64_t size) {
    std::lock_guard lk(grave_m);
    grave.push_back({submit_seq.load(), nullptr, {uint64_t(block), off, size}});
}

// Only the ordered primary pre-pass can publish device-local buffers. Recording workers
// bind those buffers but never emit transfer commands, and the speculative loader cannot
// publish a device-local buffer before its transfer is recorded.
Buffer* Renderer::geometry_staging(uint64_t bytes, StagingSpan& span) {
    auto& sb = subs[rc().cur];
    if (!sb.geo_staging.empty()) {
        span = staging_span(sb.geo_staging.back().size, sb.geo_staging_used, bytes);
        if (span.valid) {
            sb.geo_staging_used = span.offset + span.size;
            return &sb.geo_staging.back();
        }
    }
    const uint64_t capacity = staging_page_size(bytes, sb.geo_staging_committed);
    if (!capacity) return nullptr;
    Buffer page = make_native_buffer(capacity, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0, true);
    if (!page.map) return nullptr;
    sb.geo_staging.push_back(page);
    sb.geo_staging_committed += capacity;
    span = staging_span(capacity, 0, bytes);
    sb.geo_staging_used = span.offset + span.size;
    return &sb.geo_staging.back();
}

// Guest memory [address, address+size) copied to out: geometry that is no engine buffer, or an
// engine buffer's bytes a draw needs on the CPU.
bool Renderer::read_geometry_range(const Draw::Res& res,uint64_t address,uint64_t size,void* out){
    if(!size)return true;
    const auto reject=[&]{++geometry_range_rejects;return false;};
    if(address<0x10000||size>(64ull<<20)||!res.id)return reject();  // (only an engine buffer's bytes)
    if(res.id){
        if(address<res.base||address-res.base>res.size||size>res.size-(address-res.base))return reject();
        // An engine index buffer's bytes, from the copy its native buffer keeps (moves do not
        // change them); otherwise where the engine keeps them now, while the same resource
        // still owns that address.
        {
            std::shared_lock rd(nbuf_mu);
            const auto it = res.object ? nbuf.find(res.object) : nbuf.end();
            if (it != nbuf.end() && it->second.id == uint32_t(res.id >> 32) && it->second.cpu &&
                it->second.cpu->size() >= res.size) {
                std::memcpy(out, it->second.cpu->data() + (address - res.base), size);
                ++geometry_owned_range_reads;
                return true;
            }
        }
        if(!opt.res_current||!res.object||opt.res_current(res.object)!=res.id)return reject();
    }
    MappingSpans spans;
    if(!guest_capture_read_spans(address,size,spans)||
       !guest_copy_current_spans(address,size,spans,out))return reject();
    if(res.id&&opt.res_current(res.object)!=res.id)return reject();
    if(res.id)++geometry_current_range_reads;
    return true;
}
thread_local Renderer::Recorder* Renderer::tr = nullptr;

void Renderer::evict_textures() {
    // Non-engine textures (CPU-written memory) not drawn for a while (frames, not submissions).
    const uint64_t horizon = 1800, now = st.frames;
    if (now < horizon) return;
    std::vector<TextureKey> drop;
    for (auto& [k, img] : textures)
        if (img && img->last_frame + horizon < now) drop.push_back(k);
    for (const auto& k : drop) {
        auto it = textures.find(k);
        bury(std::move(it->second));  // (freed once every recording that may use it has completed)
        textures.erase(it); ++views_gen;
    }
    if (!drop.empty()) st.evicted += drop.size();
}

// The render target a T# reads is the one whose surface it describes: the image at that address
// with the T#'s size and format. The game reuses memory for several targets within a frame
// (different sizes or formats at one address); each has its own image, and a T# names one of them
// by its descriptor. Which target was drawn last never decides it, so the answer does not depend
// on the order in which command lists reach the renderer. Measured in Earth patrol: 99.7% of
// sampled targets match exactly one image this way; depth is sampled through a colour format,
// so it matches by size; a T# that matches no image of its size gets the address's current target.
Image* Renderer::target_for(const fmt::TSharp& ts) {
    auto rt = target_by_base.find(ts.base);
    if (rt == target_by_base.end()) return nullptr;  // (not a target now: see target_current)
    const auto all = images_by_base.find(ts.base);
    if (all == images_by_base.end()) return rt->second;
    const VkFormat f = fmt::vk_format(ts.dfmt, ts.nfmt);
    Image *exact = nullptr, *depth = nullptr, *sized = nullptr;
    for (Image* c : all->second) {  // (creation order: the newest of equals wins)
        // (an image made for an engine record that no pass has rendered to yet holds nothing:
        // the memory's contents are another alias's)
        if (!c->bound || c->w != ts.width || c->h != ts.height) continue;
        sized = c;
        if (c->depth) depth = c;
        else if (c->format == f) exact = c;
    }
    return exact ? exact : depth ? depth : sized ? sized : rt->second;
}

thread_local Image* tv_texture = nullptr;  // (texture_view: the uploaded texture it returned a view of, if any)
// The view of a texture that is no engine resource: a depth target's stencil plane, a render
// target (by the surface the T# describes), or CPU-written memory (upload_texture).
ViewHandle Renderer::texture_view(const uint32_t* t, gcn::TexDim dim) {
    tv_texture = nullptr;
    const auto vt = view_type(dim);
    if (!t) return {dummy_views[int(dim) * 3], 0, uint8_t(dim), 0, true};
    const auto ts = fmt::decode_tsharp(t);
    VkComponentMapping comp{swz(ts.dst_sel & 7), swz(ts.dst_sel >> 3 & 7), swz(ts.dst_sel >> 6 & 7),
                            swz(ts.dst_sel >> 9 & 7)};
    // (a render target is named by its T#, resolved at the draw call: record_view. What is left is a
    // texture the CPU writes.)
    ++cpu_texture_samples;
    const auto it = textures.find(tex_key(t, 0));
    Image* img = it != textures.end() ? it->second.get() : nullptr;
    const uint8_t fallback_kind = ts.nfmt == 4 ? 1u : ts.nfmt == 5 ? 2u : 0u;
    // A CPU-written texture the CPU wrote again since its copy (marked stale: the glyph cache, for one,
    // writes new glyphs from another thread at any time) or not copied yet: copied now, in the upload
    // slot that goes before this list. (It used to get the placeholder instead, black with alpha 0,
    // and keep it: with the text's glyph table that draws every glyph as its cell's box.)
    if (!img || img->stale) {
        Image* got = nullptr;
        {
            auto slot = to_upload_slot();
            got = upload_texture(t);
            flush_uploads();
        }
        img = got && !got->stale ? got : nullptr;
        if (img) ++cpu_texture_late_copies;
    }
    if (!img) return {dummy_views[int(dim) * 3 + fallback_kind], 0, uint8_t(dim), fallback_kind, fallback_kind == 0};
    img->last_used = rc().submit_no;
    img->last_frame = st.frames;
    tv_texture = img;
    // (compared again when the list is submitted: written since -> copied again, ahead of it; Sub::dyn.
    // Not a texture its writer copies at the write.)
    if (rc().lr && img->src_size && !img->written_at_source) {
        Sub::DynUse u;
        std::memcpy(u.t, t, sizeof u.t);
        u.hash = img->content;
        rc().dyn.push_back(u);
    }
    const uint32_t first = std::min(std::max(ts.base_level, (ts.min_lod + 255) >> 8), img->levels ? img->levels - 1 : 0);
    return view(img, vt, comp, first, false);
}

// The view a T# reads a render target through: its stencil, its depth, or its colour with the T#'s
// swizzle (a target the engine binds with swapped red and blue is read back in the T#'s order).
ViewHandle Renderer::record_view(Image* img, bool stencil, const uint32_t* t) {
    const auto ts = fmt::decode_tsharp(t);
    if (stencil) return view(img, VK_IMAGE_VIEW_TYPE_2D, {}, 0, true, true);
    if (img->depth) return view(img, VK_IMAGE_VIEW_TYPE_2D, {}, 0, true);
    VkComponentMapping comp{swz(ts.dst_sel & 7), swz(ts.dst_sel >> 3 & 7), swz(ts.dst_sel >> 6 & 7), swz(ts.dst_sel >> 9 & 7)};
    if (img->swap == 1) {
        auto back = [](VkComponentSwizzle s) {
            return s == VK_COMPONENT_SWIZZLE_R ? VK_COMPONENT_SWIZZLE_B : s == VK_COMPONENT_SWIZZLE_B ? VK_COMPONENT_SWIZZLE_R : s;
        };
        comp = {back(comp.r), back(comp.g), back(comp.b), back(comp.a)};
    }
    return view(img, img->is3d ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D, comp, 0, false);
}

uint16_t Renderer::sampler_id(const uint32_t* s, bool nearest) {
    if (!s) return 0;
    VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sci.addressModeU = address_mode(s[0] & 7);
    sci.addressModeV = address_mode(s[0] >> 3 & 7);
    sci.addressModeW = address_mode(s[0] >> 6 & 7);
    const uint32_t aniso = s[0] >> 9 & 7, cmp = s[0] >> 12 & 7;
    sci.unnormalizedCoordinates = VK_FALSE;
    sci.minLod = float(s[1] & 0xFFF) / 256.0f;
    sci.maxLod = float(s[1] >> 12 & 0xFFF) / 256.0f;
    int32_t bias = int32_t(s[2] & 0x3FFF);
    if (bias & 0x2000) bias -= 0x4000;
    sci.mipLodBias = std::clamp(float(bias) / 256.0f, -15.99f, 15.99f);
    // XY filter modes: 0 point, 1 bilinear, 2 anisotropic point, 3 anisotropic bilinear. The anisotropy
    // ratio (word 0 bits 9-11: 1, 2, 4, 8, 16) applies when either filter is anisotropic.
    const uint32_t mag = s[2] >> 20 & 3, min = s[2] >> 22 & 3, mip = s[2] >> 26 & 3;
    sci.magFilter = (mag & 1) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    sci.minFilter = (min & 1) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    sci.mipmapMode = mip == 2 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    if ((mag >= 2 || min >= 2) && aniso && ctx.max_anisotropy > 1.0f) {
        sci.anisotropyEnable = VK_TRUE;
        sci.maxAnisotropy = std::min(float(1u << std::min(aniso, 4u)), ctx.max_anisotropy);
    }
    if (nearest) {
        sci.magFilter = sci.minFilter = VK_FILTER_NEAREST;
        sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sci.anisotropyEnable = VK_FALSE;
        sci.maxAnisotropy = 0;
    }
    if (mip == 0) sci.maxLod = sci.minLod;
    if (sci.maxLod < sci.minLod) sci.maxLod = sci.minLod;
    (void)cmp;  // (the recompiled shaders compare themselves)
    const uint32_t border = s[3] >> 30;
    sci.borderColor = border == 1 ? VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK
                    : border == 2 ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE
                                  : VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    // Canonicalize precisely the effective Vulkan sampler state. Retail
    // padding, ignored compare bits and equivalent filter encodings
    // must not each consume another permanent descriptor.
    const uint64_t key=uint64_t(sci.addressModeU)|(uint64_t(sci.addressModeV)<<3)|
        (uint64_t(sci.addressModeW)<<6)|(uint64_t(uint32_t(sci.minLod*256))<<9)|
        (uint64_t(uint32_t(sci.maxLod*256))<<21)|(uint64_t(s[2]&0x3fff)<<33)|
        (uint64_t(sci.magFilter)<<47)|(uint64_t(sci.minFilter)<<48)|
        (uint64_t(sci.mipmapMode)<<49)|(uint64_t(sci.borderColor)<<50)|
        (uint64_t(sci.anisotropyEnable ? uint32_t(sci.maxAnisotropy) : 0)<<53);
    {
        std::shared_lock rd(samplers_mu);
        auto it=samplers.find(key);
        if(it!=samplers.end())return it->second.id;
    }
    std::unique_lock wr(samplers_mu);
    if(auto it=samplers.find(key);it!=samplers.end())return it->second.id;
    if(!bindless_set||next_sampler_id>=gcn::kMaxBindlessSamplers){
        if(++sampler_exhausted<=8)log("native renderer: sampler descriptors exhausted");
        return 0;
    }
    VkSampler smp = VK_NULL_HANDLE;
    if(vkCreateSampler(ctx.device,&sci,nullptr,&smp)!=VK_SUCCESS||!smp){
        ++sampler_create_failed;return 0;
    }
    uint16_t id = 0;
    {
        std::lock_guard lk(bindless_m);
        if (next_sampler_id < gcn::kMaxBindlessSamplers) id = next_sampler_id++;
    }
    if(!id){vkDestroySampler(ctx.device,smp,nullptr);++sampler_exhausted;return 0;}
    if (id && bindless_set) {
        VkDescriptorImageInfo ii{smp, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_GENERAL};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, bindless_set, gcn::kBindlessSamplerBinding,
                               id, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &ii, nullptr, nullptr};
        vkUpdateDescriptorSets(ctx.device, 1, &w, 0, nullptr);
    }
    samplers[key] = {smp, id};
    if (sci.anisotropyEnable) ++samplers_anisotropic;
    return id;
}

uint64_t Renderer::shader_code_hash(const uint8_t* obj, bool vs, uint64_t res) {
    if (!obj || uint64_t(obj) < 0x10000) return 0;
    const uint64_t ok = shader_object_key(obj, vs, res);
    auto it = obj_code_hash.find(ok);
    if (it != obj_code_hash.end()) {
        if (res) hash_to_obj[mix(it->second, vs)] = {obj, res};
        return it->second;
    }
    const GnmShader g = parse_shader(obj, vs);
    if (!g.code || !g.code_size) return 0;
    uint64_t h = mix(hash_bytes(g.code, g.code_size), g.fetch && g.fetch_size ? hash_bytes(g.fetch, g.fetch_size) : 0);
    h = mix(h, uint64_t(g.user_sgprs) | (uint64_t(g.ps_input_addr) << 32));
    for (const auto& u : g.slots)
        h = mix(h, uint64_t(u.type) | uint64_t(u.api_slot) << 8 | uint64_t(u.start_reg) << 16 | uint64_t(u.flags) << 24);
    h = mix(h, g.slots.size());
    for (uint16_t semantic : g.semantics) h = mix(h, semantic);
    h = mix(h, g.semantics.size()) | 1ull;
    obj_code_hash[ok] = h;
    if (res) hash_to_obj[mix(h, vs)] = {obj, res};
    return h;
}

uint64_t Renderer::shader_tex_mask64(const uint8_t* obj, bool vs, uint64_t res) const {
    if (!obj) return 0;
    const uint64_t ok = shader_object_key(obj, vs, res);
    // Avoid contending on a shared mutex twice per draw. Only cache published
    // masks; a missing entry may become known during shader translation.
    struct Entry { const Renderer* owner = nullptr; uint64_t key = 0, epoch = 0, mask = 0; };
    static thread_local std::array<Entry, 256> local{};
    Entry& e = local[(ok ^ (ok >> 8) ^ (ok >> 16)) & (local.size() - 1)];
    const uint64_t epoch = shader_mask_epoch.load(std::memory_order_acquire);
    if (e.owner == this && e.key == ok && e.epoch == epoch) return e.mask;
    std::shared_lock lk(shader_mask_m);
    auto it = obj_tex_mask64.find(ok);
    if (it == obj_tex_mask64.end()) return ~0ull;
    e = {this, ok, shader_mask_epoch.load(std::memory_order_relaxed), it->second};
    return e.mask;
}

void Renderer::publish_shader_mask(uint64_t key, uint16_t mask) {
    uint64_t m4 = 0;
    for (int i = 0; i < 16; ++i) if (mask >> i & 1) m4 |= 0xFull << (i * 4);
    std::unique_lock lk(shader_mask_m);
    auto [it, inserted] = obj_tex_mask64.try_emplace(key, m4);
    if (inserted || it->second != m4) {
        it->second = m4;
        shader_mask_epoch.fetch_add(1, std::memory_order_release);
    }
}

void Renderer::warm_shader_specs(const uint8_t* obj, bool vs, uint64_t res) {
    if (!obj || uint64_t(obj) < 0x10000 || warm_specs_by_shader.empty()) return;
    std::vector<size_t> candidates;
    {
        std::lock_guard lk(pipe_m);
        if (!opt.res_current || opt.res_current(uint64_t(obj)) != res) return;
        const uint64_t ch = shader_code_hash(obj, vs, res);
        if (!ch) return;
        auto it = warm_specs_by_shader.find(mix(ch, vs));
        if (it == warm_specs_by_shader.end()) return;
        candidates = it->second;
    }
    auto live = [&](const ShaderRef& ref) {
        return ref.obj && ref.res && opt.res_current && opt.res_current(uint64_t(ref.obj)) == ref.res;
    };
    for (size_t i : candidates) {
        // Do not monopolize the pipeline lock across an entire material's
        // warmup batch. Foreground misses can acquire it between builds.
        std::this_thread::yield();
        std::lock_guard lk(pipe_m);
        if (spec_warmed[i]) continue;
        const DiskPipeSpec sp = pipe_specs[i];
        auto vit = hash_to_obj.find(mix(sp.vs_hash, true));
        if (vit == hash_to_obj.end() || !live(vit->second)) continue;
        const ShaderRef vref = vit->second;
        ShaderRef pref{};
        if (sp.ps_hash) {
            auto pit = hash_to_obj.find(mix(sp.ps_hash, false));
            if (pit == hash_to_obj.end() || !live(pit->second)) continue;
            pref = pit->second;
        }
        spec_warmed[i] = 1;
        Draw d{};
        d.kind = Draw::Indexed;
        d.vs = vref.obj;
        d.ps = pref.obj;
        d.shader_res[0] = vref.res;
        d.shader_res[1] = pref.res;
        d.prim = sp.state.prim;
        d.state = render_state(sp.state);
        d.vb_sig = sp.vb_sig;
        d.tex_sig[0] = sp.tex_sig[0];
        d.tex_sig[1] = sp.tex_sig[1];
        for (int s = 0; s < 2; ++s) {
            d.tex_mask[s] = 0xFFFF;
            for (int k = 0; k < 16; ++k) d.tex_dk[s][k] = sp.tex_dk[s][k];
        }
        for (int k = 0; k < 16; ++k) {
            d.vb[k].stride = sp.vb_stride[k];
            d.vb[k].dfmt = sp.vb_format[k] & 15, d.vb[k].nfmt = sp.vb_format[k] >> 4;
        }
        Image c_imgs[8]{}, d_img{};
        Image* c_ptrs[8]{};
        for (int k = 0; k < 8; ++k) {
            if (sp.color_fmt[k]) {
                c_imgs[k].format = VkFormat(sp.color_fmt[k]);
                c_ptrs[k] = &c_imgs[k];
            }
        }
        Image* d_ptr = nullptr;
        if (sp.depth_fmt) {
            d_img.format = VkFormat(sp.depth_fmt);
            d_img.depth = true;
            d_img.stencil = sp.depth_stencil != 0;
            d_ptr = &d_img;
        }
        Pipeline* p = pipeline_resolve(d, c_ptrs, d_ptr);
        if (!p) spec_warmed[i] = 0;
        if (p) {
            const uint64_t pk = pipe_key(d, c_ptrs, d_ptr);
            std::lock_guard mk(memo_m);
            const size_t mask = pipe_memo.size() - 1;
            for (size_t pr = 0; pr < 4; ++pr) {
                PipeMemo& me = pipe_memo[(pk + pr) & mask];
                if (!me.p || me.key == pk) { me = {pk, 1, p}; break; }
            }
        }
    }
}

void Renderer::load_shader_disk() {
    shader_disk_fresh = true;
    if (!opt.pipeline_cache) return;
    shader_disk_path = std::string(opt.pipeline_cache) + ".shaders";
    FILE* f = std::fopen(shader_disk_path.c_str(), "rb");
    if (!f) return;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> file(n > 0 ? size_t(n) : 0);
    if (!file.empty() && std::fread(file.data(), 1, file.size(), f) != file.size()) file.clear();
    std::fclose(f);
    const std::string id = shader_disk_id();
    if (file.size() < id.size() || std::memcmp(file.data(), id.data(), id.size()) != 0) {
        if (!file.empty()) log("native renderer: shader cache is from another build, translating again");
        return;  // (started over at the first save)
    }
    // index every record, frame by frame; the decompressed frames are not kept
    size_t at = id.size(), records = 0, raw_total = 0;
    std::vector<uint8_t> raw;
    while (at < file.size()) {
        const size_t fsz = ZSTD_findFrameCompressedSize(file.data() + at, file.size() - at);
        const unsigned long long rsz = ZSTD_isError(fsz) ? ZSTD_CONTENTSIZE_ERROR : ZSTD_getFrameContentSize(file.data() + at, fsz);
        if (ZSTD_isError(fsz) || rsz == ZSTD_CONTENTSIZE_ERROR || rsz == ZSTD_CONTENTSIZE_UNKNOWN || rsz > (256u << 20)) break;
        raw.resize(size_t(rsz));
        if (ZSTD_isError(ZSTD_decompress(raw.data(), raw.size(), file.data() + at, fsz))) break;
        const uint32_t fi = uint32_t(shader_disk_frames.size());
        shader_disk_frames.push_back({at, uint32_t(fsz)});
        for (size_t r = 0; raw.size() - r >= 24;) {
            uint64_t k, code;
            uint16_t mask;
            uint32_t len;
            std::memcpy(&k, raw.data() + r, 8);
            std::memcpy(&code, raw.data() + r + 8, 8);
            std::memcpy(&mask, raw.data() + r + 16, 2);
            std::memcpy(&len, raw.data() + r + 20, 4);
            if (raw.size() - r - 24 < len) break;
            shader_disk_index[k] = {size_t(fi) << 40 | (r + 24), len};
            shader_disk_masks[code] = mask;
            r += 24 + len, ++records;
        }
        raw_total += raw.size();
        at += fsz;
    }
    shader_disk_fresh = false;
    if (at != file.size()) {  // the end was cut short (a crash while saving): drop it, keep the good frames
        std::error_code ec;
        std::filesystem::resize_file(shader_disk_path, at, ec);
    }
    log("native renderer: shader cache %.1f MiB on disk (%.1f MiB of translations), %zu translations%s",
        double(file.size()) / 1048576.0, double(raw_total) / 1048576.0, records, at != file.size() ? " (cut short: truncated)" : "");
}

const uint8_t* Renderer::shader_disk_frame(uint32_t fi) {  // (pipe_m held)
    for (size_t i = 0; i < shader_disk_recent.size(); ++i)
        if (shader_disk_recent[i].first == fi) {
            if (i + 1 != shader_disk_recent.size()) std::rotate(shader_disk_recent.begin() + ptrdiff_t(i), shader_disk_recent.begin() + ptrdiff_t(i) + 1, shader_disk_recent.end());
            return shader_disk_recent.back().second.data();
        }
    if (fi >= shader_disk_frames.size()) return nullptr;
    const DiskFrame& fr = shader_disk_frames[fi];
    std::vector<uint8_t> comp(fr.comp_size);
    FILE* f = std::fopen(shader_disk_path.c_str(), "rb");
    if (!f) return nullptr;
    std::fseek(f, long(fr.file_off), SEEK_SET);
    const bool ok = std::fread(comp.data(), 1, comp.size(), f) == comp.size();
    std::fclose(f);
    if (!ok) return nullptr;
    const unsigned long long rsz = ZSTD_getFrameContentSize(comp.data(), comp.size());
    if (rsz == ZSTD_CONTENTSIZE_ERROR || rsz == ZSTD_CONTENTSIZE_UNKNOWN) return nullptr;
    std::vector<uint8_t> raw(static_cast<size_t>(rsz));
    if (ZSTD_isError(ZSTD_decompress(raw.data(), raw.size(), comp.data(), comp.size()))) return nullptr;
    if (shader_disk_recent.size() >= 8) shader_disk_recent.erase(shader_disk_recent.begin());
    shader_disk_recent.emplace_back(fi, std::move(raw));
    return shader_disk_recent.back().second.data();
}

void Renderer::load_pipeline_specs() {
    if (!opt.pipeline_cache) return;
    const std::string path = std::string(opt.pipeline_cache) + ".specs.v4";
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (n > 0 && (size_t(n) % sizeof(DiskPipeSpec)) == 0) {
        const size_t cnt = size_t(n) / sizeof(DiskPipeSpec);
        pipe_specs.resize(cnt);
        if (std::fread(pipe_specs.data(), sizeof(DiskPipeSpec), cnt, f) == cnt) {
            spec_warmed.assign(cnt, 0);
            for (size_t i = 0; i < pipe_specs.size(); ++i) {
                const auto& sp = pipe_specs[i];
                pipe_spec_hashes.insert(hash_bytes(&sp, sizeof sp));
                warm_specs_by_shader[mix(sp.vs_hash, true)].push_back(i);
                if (sp.ps_hash) warm_specs_by_shader[mix(sp.ps_hash, false)].push_back(i);
            }
            log("native renderer: loaded %zu persistent pipeline specs from %s", cnt, path.c_str());
        } else {
            pipe_specs.clear();
        }
    }
    std::fclose(f);
}

Shader* Renderer::shader(const Draw& dr, bool vs, const gcn::TexDim* dims, const uint8_t* kinds, uint32_t uint_in,
                         uint32_t sint_in, uint32_t scaled_in, std::unique_ptr<Shader>* detach) {
    const uint8_t* obj = vs ? dr.vs : dr.ps;
    const uint64_t res = dr.shader_res[vs ? 0 : 1];
    const uint64_t object_key = shader_object_key(obj, vs, res);
    const uint64_t code_hash = shader_code_hash(obj, vs, res);
    const uint64_t vs_hash = vs ? 0 : shader_code_hash(dr.vs, true, dr.shader_res[0]);
    const uint64_t native_id = code_hash ? code_hash : object_key;
    const uint64_t link_id = vs_hash ? vs_hash : shader_object_key(dr.vs, true, dr.shader_res[0]);
    // Active texture slots are learned per object epoch. Modules are shared
    // between different objects only when their shader content and linkage match.
    gcn::TexDim masked_dims[16];
    uint8_t masked_kinds[16] = {};
    for (int i = 0; i < 16; ++i) masked_dims[i] = dims[i], masked_kinds[i] = kinds[i];
    {
        uint64_t m64 = shader_tex_mask64(obj, vs, res);
        if (auto mit = shader_disk_masks.find(mix(native_id, vs)); mit != shader_disk_masks.end())
            for (int i = m64 = 0; i < 16; ++i)
                if (mit->second >> i & 1) m64 |= 0xFull << (i * 4);
        for (int i = 0; i < 16; ++i) {
            if (!((m64 >> (i * 4)) & 0xF)) {
                masked_dims[i] = gcn::TexDim::Tex2D;
                masked_kinds[i] = 0;
            }
        }
    }
    uint64_t key = mix(mix(native_id, vs), hash_bytes(masked_dims, 16 * sizeof(gcn::TexDim)));
    key = mix(mix(key, hash_bytes(masked_kinds, 16)), uint64_t(uint_in) | uint64_t(sint_in) << 32);
    if (scaled_in) key = mix(key, scaled_in);
    // parameter locations: fixed by semantic (no dependence on the other stage), or, for a shader outside the
    // game's semantics, the pixel shader follows its vertex shader's export indices
    const GnmShader g = parse_shader(obj, vs);
    const bool fixed = fixed_semantics(g) && (vs || !dr.vs || fixed_semantics(parse_shader(dr.vs, true)));
    key = mix(key, fixed ? 0x5E3Aull : (vs ? 0 : link_id));
    auto it = shaders.find(key);
    if (it != shaders.end()) {
        if (detach) return nullptr;
        if (it->second->ok) publish_shader_mask(object_key, it->second->res.tex_mask);
        return it->second.get();
    }
    auto sh = std::make_unique<Shader>();
    gcn::ShaderDesc d;
    d.stage = vs ? gcn::Stage::Vertex : gcn::Stage::Pixel;
    d.id = uint64_t(obj);
    d.code = g.code, d.code_size = g.code_size, d.slots = g.slots, d.user_sgprs = g.user_sgprs;
    d.ps_input_addr = g.ps_input_addr, d.fetch = g.fetch, d.fetch_size = g.fetch_size;
    for (int i = 0; i < 16; ++i) d.tex_dims[i] = masked_dims[i], d.tex_kind[i] = masked_kinds[i];
    d.uint_inputs = uint_in, d.sint_inputs = sint_in, d.scaled_inputs = scaled_in;
    if (fixed && vs) {
        std::memset(d.export_location, 0xFE, sizeof d.export_location);  // exports without a semantic: dropped
        d.zero_outputs = (1u << kSemanticCount) - 1;
        for (uint16_t e : g.semantics) {
            const uint32_t loc = (e & 0xFF) - kSemanticBase;
            d.export_location[e >> 8 & 0x1F] = uint8_t(loc);
            d.zero_outputs &= ~(1u << loc);
        }
    } else if (fixed) {
        d.remap_inputs = true;
        std::memset(d.input_location, 0xFF, sizeof d.input_location);
        for (size_t i = 0; i < g.semantics.size() && i < 32; ++i) d.input_location[i] = uint8_t((g.semantics[i] & 0xFF) - kSemanticBase);
    } else if (!vs) {
        const GnmShader v = parse_shader(dr.vs, true);
        d.remap_inputs = true;
        std::memset(d.input_location, 0xFF, sizeof d.input_location);
        for (size_t i = 0; i < g.semantics.size() && i < 32; ++i)
            for (uint16_t e : v.semantics)
                if ((e & 0xFF) == (g.semantics[i] & 0xFF)) d.input_location[i] = uint8_t(e >> 8 & 0x1F);
    }
    if (const char* dir = std::getenv("D1_NG_DUMP_GCN"); dir && g.code && g.code_size) {  // for d1-shadertool dis
        char path[512];
        std::snprintf(path, sizeof path, "%s/%s_%p.code", dir, vs ? "vs" : "ps", (const void*)obj);
        if (FILE* f = std::fopen(path, "wb")) std::fwrite(g.code, 1, g.code_size, f), std::fclose(f);
        if (g.fetch && g.fetch_size) {
            std::snprintf(path, sizeof path, "%s/%s_%p.fetch", dir, vs ? "vs" : "ps", (const void*)obj);
            if (FILE* f = std::fopen(path, "wb")) std::fwrite(g.fetch, 1, g.fetch_size, f), std::fclose(f);
        }
    }
    // the cache key holds only content (code hashes, variant): it is the same in every run
    const bool cacheable = code_hash && (vs || fixed || vs_hash);
    bool from_disk = false, translated_now = false;
    const bool code_known = shader_disk_masks.count(mix(native_id, vs)) != 0;
    if (g.code && g.code_size) {
        const auto t0 = std::chrono::steady_clock::now();
        if (auto dit = cacheable ? shader_disk_index.find(key) : shader_disk_index.end();
            dit != shader_disk_index.end() && dit->second.first != SIZE_MAX)
            if (const uint8_t* fr = shader_disk_frame(uint32_t(dit->second.first >> 40)))
                from_disk = gcn::read_result(fr + (dit->second.first & ((1ull << 40) - 1)), dit->second.second, sh->res);
        if (from_disk) ++shader_disk_hits;
        else {
            // (the caller holds pipe_m: let it go while translating, so draws and the other compile
            // threads are not held up by this shader; the maps are only touched again after relocking)
            pipe_m.unlock();
            sh->res = gcn::recompile(d);
            pipe_m.lock();
            translated_now = true;
        }
        if (const char* dir = std::getenv("D1_NG_DUMP_SPV")) {  // every translated shader, for spirv-val
            static int n = 0;
            char path[512];
            std::snprintf(path, sizeof path, "%s/%04d_%s_%p.spv", dir, n++, vs ? "vs" : "ps", (const void*)obj);
            if (FILE* f = std::fopen(path, "wb")) {
                std::fwrite(sh->res.spirv.data(), 4, sh->res.spirv.size(), f);
                std::fclose(f);
            }
        }
        VkShaderModuleCreateInfo mci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        mci.codeSize = sh->res.spirv.size() * 4;
        mci.pCode = sh->res.spirv.data();
        sh->ok = !sh->res.spirv.empty() && vkCreateShaderModule(ctx.device, &mci, nullptr, &sh->module) == VK_SUCCESS;
        st.t_translate += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
        if (!sh->res.problems.empty() && sh->ok) {
            static int logged = 0;
            if (logged++ < 20)
                log("native renderer: %s shader %p: %s", vs ? "vertex" : "pixel", (const void*)obj,
                    sh->res.problems[0].c_str());
        }
    }
    ++st.shaders;
    if (!sh->ok) ++st.bad_shaders;
    Shader* out = sh.get();
    const uint16_t actual_tmask = out->res.tex_mask;
    // A failed translation must not publish an empty usage mask or poison a
    // canonical key used by a later valid variant.
    if (out->ok) {
        for (int i = 0; i < 16; ++i)
            if (!(actual_tmask >> i & 1)) {
                masked_dims[i] = gcn::TexDim::Tex2D;
                masked_kinds[i] = 0;
            }
        publish_shader_mask(object_key, actual_tmask);
    }
    uint64_t canon_key = mix(mix(native_id, vs), hash_bytes(masked_dims, 16 * sizeof(gcn::TexDim)));
    canon_key = mix(mix(canon_key, hash_bytes(masked_kinds, 16)), uint64_t(uint_in) | uint64_t(sint_in) << 32);
    if (scaled_in) canon_key = mix(canon_key, scaled_in);
    canon_key = mix(canon_key, fixed ? 0x5E3Aull : (vs ? 0 : link_id));
    if (translated_now) {
        if (!cacheable) ++shader_miss_uncacheable;
        else if (auto di = shader_disk_index.find(canon_key); di != shader_disk_index.end() && di->second.first != SIZE_MAX) ++shader_miss_key;
        else if (code_known) ++shader_miss_variant;
        else ++shader_miss_code;
    }
    if (translated_now && cacheable && out->ok && opt.pipeline_cache && !shader_disk_index.count(canon_key)) {
        // record: canonical key, code key, the code's texture slots, size, Result
        struct { uint64_t key, code; uint16_t mask, pad; uint32_t n; } h{canon_key, mix(native_id, vs), actual_tmask, 0, 0};
        const std::vector<uint8_t> b = gcn::write_result(out->res);
        h.n = uint32_t(b.size());
        static_assert(sizeof h == 24);
        const auto* hp = reinterpret_cast<const uint8_t*>(&h);
        shader_disk_new.insert(shader_disk_new.end(), hp, hp + sizeof h);
        shader_disk_new.insert(shader_disk_new.end(), b.begin(), b.end());
        shader_disk_index[canon_key] = {SIZE_MAX, 0};  // (written once per run)
        shader_disk_masks[mix(native_id, vs)] = actual_tmask;
    }
    if (sh) sh->key = canon_key;
    if (detach) {
        if (shaders.count(canon_key)) return nullptr;  // (a draw made it meanwhile)
        *detach = std::move(sh);
        return detach->get();
    }
    auto [cit, inserted] = shaders.try_emplace(canon_key, std::move(sh));
    if (!inserted && sh && sh->module) vkDestroyShaderModule(ctx.device, sh->module, nullptr);
    return cit->second.get();
}

uint32_t topology_of(uint32_t prim, VkPrimitiveTopology& t) {
    switch (prim) {
    case 1: t = VK_PRIMITIVE_TOPOLOGY_POINT_LIST; return 1;
    case 2: t = VK_PRIMITIVE_TOPOLOGY_LINE_LIST; return 1;
    case 3: t = VK_PRIMITIVE_TOPOLOGY_LINE_STRIP; return 1;
    case 4: t = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; return 1;
    case 5: t = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN; return 1;
    case 6: t = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP; return 1;
    case 0x11: t = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; return 3;  // rect list: geometry shader
    case 0x13: t = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; return 2;  // quad list: indices rebuilt
    default: return 0;
    }
}

gcn::TexDim slot_dim(const uint32_t* t) {
    return t ? tex_dim(fmt::decode_tsharp(t).type) : gcn::TexDim::Tex2D;
}

// Memoized: a draw's pipeline depends only on its shaders, primitive, render state, vertex
// formats (dr.vb_sig), target formats and its pre-resolved 4-bit per-slot (TexDim, tex_kind)
// signatures (dr.tex_sig[0..1]). Because dr.tex_sig already incorporates resolved render-target
// dimensions and integer kinds, pipe_key is invariant across render-target rebinds.
uint64_t Renderer::pipe_key(const Draw& dr,uint64_t color_signature,uint64_t depth_signature) const {
    // Mask dr.tex_sig[0..1] to the active texture slots actually sampled by dr.vs and dr.ps,
    // and exclude dr.tex_mask[0..1] so leftover textures in unused device slots never cause misses.
    uint64_t k = mix(mix(shader_object_key(dr.vs, true, dr.shader_res[0]),
                         shader_object_key(dr.ps, false, dr.shader_res[1])), uint64_t(dr.prim));
    k = mix(mix(k, dr.state), dr.vb_sig);
    const uint64_t tsig0 = dr.tex_sig[0] & shader_tex_mask64(dr.vs, true, dr.shader_res[0]);
    const uint64_t tsig1 = dr.ps ? (dr.tex_sig[1] & shader_tex_mask64(dr.ps, false, dr.shader_res[1])) : 0;
    k = mix(mix(k, tsig0), tsig1);
    return mix(mix(k,color_signature),depth_signature);
}

void Renderer::memo_put(uint64_t k, Pipeline* p) {  // (memo_m held)
    const size_t mask = pipe_memo.size() - 1;
    for (size_t pr = 0; pr < 4; ++pr) {
        PipeMemo& e = pipe_memo[(k + pr) & mask];
        if (!e.p || e.key == k || pr == 3) { e = {k, 1, p}; break; }
    }
}

// A draw's pipeline: from the memo, else resolved here (shaders come from the shader cache).
Pipeline* Renderer::draw_pipeline(const Draw& dr, Image* const* colors, Image* depth, uint64_t k) {
    const size_t mask = pipe_memo.size() - 1;
    {
        std::lock_guard lk(memo_m);
        for (size_t pr = 0; pr < 4; ++pr) {
            PipeMemo& e = pipe_memo[(k + pr) & mask];
            if (e.key == k && e.p) return ++st.memo_hits, e.p;
            if (!e.p) break;
        }
        ++st.memo_misses;
    }
    std::lock_guard lk(pipe_m);
    Pipeline* p = pipeline_resolve(dr, colors, depth);
    if (p) {
        const uint64_t k2 = pipe_key(dr, colors, depth);  // (after translation published the slot masks)
        std::lock_guard mk(memo_m);
        memo_put(k, p);
        if (k2 != k) memo_put(k2, p);
    }
    return p;
}

// The draw needs it now: build it here unless a compile thread already is, then wait for that.
// A draw is never skipped for a pipeline that can be built (a skipped pass leaves its targets stale).
bool Renderer::pipeline_now(Pipeline* p) {
    if (p->ready()) return true;
    if (!p->claimed.exchange(true, std::memory_order_acq_rel)) {
        auto j = std::static_pointer_cast<PipelineJob>(p->job);
        ++st.waiting_pipeline;
        build_pipeline(*j);
    } else {
        while (p->status.load(std::memory_order_acquire) == Pipeline::Pending) std::this_thread::yield();
    }
    return p->ready();
}

// A pipeline's create call and what it points at, owned by the job.
struct Renderer::PipelineJob {
    Pipeline* p = nullptr;
    VkPipelineShaderStageCreateInfo stages[3]{};
    uint32_t nstages = 0;
    std::vector<VkVertexInputBindingDescription> vbind;
    std::vector<VkVertexInputAttributeDescription> vattr;
    VkPipelineVertexInputStateCreateInfo vi{};
    VkPipelineInputAssemblyStateCreateInfo ia{};
    VkPipelineViewportStateCreateInfo vp{};
    VkPipelineRasterizationStateCreateInfo rs{};
    VkPipelineMultisampleStateCreateInfo ms{};
    VkPipelineDepthStencilStateCreateInfo ds{};
    VkPipelineColorBlendAttachmentState cb[8]{};
    VkPipelineColorBlendStateCreateInfo cbs{};
    VkDynamicState dyn[6]{};
    VkPipelineDynamicStateCreateInfo dy{};
    VkFormat cfmt[8]{};
    VkPipelineRenderingCreateInfo rci{};
    VkGraphicsPipelineCreateInfo gci{};
    DiskPipeSpec spec{};
    const uint8_t* vs_obj = nullptr;
    const uint8_t* ps_obj = nullptr;
    const Shader* vs_shader = nullptr;
    const Shader* ps_shader = nullptr;
    uint32_t prim = 0, ncolor = 0;
    VkPipeline libs[4]{};   // vertex input, pre-rasterization, fragment shader, fragment output
    bool optimise = false;  // the second pass: the link-time-optimised pipeline from the same libraries
};

Pipeline* Renderer::pipeline_resolve(const Draw& dr, Image* const* colors, Image* depth) {
    gcn::TexDim dims[2][16];
    uint8_t kinds[2][16] = {};
    for (int s = 0; s < 2; ++s)
        for (int i = 0; i < 16; ++i) {
            const uint8_t dk = dr.tex_dk[s][i];
            if (dr.tex_mask[s] >> i & 1) {
                dims[s][i] = gcn::TexDim(dk & 3);
                kinds[s][i] = (dk >> 2) & 3;
                if (kinds[s][i] == 3) dims[s][i] = gcn::TexDim::Tex2D, kinds[s][i] = uint8_t(3 + (dk & 3));  // (a local read)
            } else {
                dims[s][i] = gcn::TexDim::Tex2D;
                kinds[s][i] = 0;
            }
        }
    Shader* vs = shader(dr, true, dims[0], kinds[0]);
    uint32_t uin = 0, sin = 0;
    for (const auto& a : vs->res.attribs)
        if (a.dfmt == 0xFF && a.location < 32) {
            const uint32_t nf = dr.vb[a.vb_slot & 15].nfmt;
            if (nf == 4) uin |= 1u << a.location;
            if (nf == 5) sin |= 1u << a.location;
        }
    uint32_t scl = 0;
    for (const auto& a : vs->res.attribs) {
        if (a.location >= 32) continue;
        const VertexStream& v = dr.vb[a.vb_slot & 15];
        const uint32_t df = a.dfmt == 0xFF ? v.dfmt : a.dfmt, nf = a.dfmt == 0xFF ? v.nfmt : a.nfmt;
        bool su, ss;
        vertex_format_here(df, nf, su, ss);
        if (su) uin |= 1u << a.location, scl |= 1u << a.location;
        if (ss) sin |= 1u << a.location, scl |= 1u << a.location;
    }
    if (uin | sin | scl) vs = shader(dr, true, dims[0], kinds[0], uin, sin, scl);
    Shader* ps = dr.ps ? shader(dr, false, dims[1], kinds[1]) : nullptr;  // no pixel shader: depth-only
    if (!vs->ok || (ps && !ps->ok)) return nullptr;
    const RenderState& st8 = render_state_of(dr.state);
    VkPrimitiveTopology topo;
    if (!topology_of(dr.prim, topo)) return nullptr;
    // key
    // Rect lists and quad lists both lower to triangle-list topology but have
    // different geometry shader / index expansion contracts. Key the guest primitive.
    uint64_t key = mix(mix(uint64_t(vs), uint64_t(ps)), dr.prim);
    for (const auto& a : vs->res.attribs) {
        const VertexStream& v = dr.vb[a.vb_slot & 15];
        key = mix(key, v.stride | uint64_t(v.nfmt | v.dfmt << 3) << 16 | uint64_t(a.index_vgpr) << 24);
    }
    key = mix(key, dr.state);
    for (int i = 0; i < 8; ++i) key = mix(key, colors[i] ? colors[i]->format : 0);
    key = mix(key, depth ? depth->format : 0);
    auto it = pipelines.find(key);
    if (it != pipelines.end()) return it->second.get();  // ready, compiling or failed: the caller checks

    auto p = std::make_unique<Pipeline>();
    p->vs = vs, p->ps = ps;
    for(const auto& a:vs->res.attribs){
        const uint16_t bit=uint16_t(1u<<(a.vb_slot&15));
        if(!(p->vertex_slots&bit)&&a.index_vgpr!=0)p->instance_slots|=bit;
        p->vertex_slots|=bit;
        if(a.index_vgpr==0)p->range_slots|=bit;
    }

    VkPipelineShaderStageCreateInfo stages[3]{{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                              {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                              {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT, stages[0].module = vs->module, stages[0].pName = "main";
    uint32_t nstages = 1;
    if (ps) {
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT, stages[1].module = ps->module, stages[1].pName = "main";
        nstages = 2;
    }
    if (dr.prim == 0x11) {
        if (!vs->rect_gs) {
            const auto words = gcn::rect_list_gs(vs->res.param_exports);
            VkShaderModuleCreateInfo mci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            mci.codeSize = words.size() * 4;
            mci.pCode = words.data();
            vkCreateShaderModule(ctx.device, &mci, nullptr, &vs->rect_gs);
        }
        stages[nstages].stage = VK_SHADER_STAGE_GEOMETRY_BIT, stages[nstages].module = vs->rect_gs;
        stages[nstages].pName = "main";
        ++nstages;
    }

    std::vector<VkVertexInputBindingDescription> vbind;
    std::vector<VkVertexInputAttributeDescription> vattr;
    for (const auto& a : vs->res.attribs) {
        const VertexStream& v = dr.vb[a.vb_slot & 15];
        const uint32_t stride = v.stride;
        uint32_t dfmt = a.dfmt, nfmt = a.nfmt;
        if (dfmt == 0xFF) dfmt = v.dfmt, nfmt = v.nfmt;
        bool su, ss;
        const VkFormat f = vertex_format_here(dfmt, nfmt, su, ss);
        if (std::none_of(vbind.begin(), vbind.end(), [&](auto& x) { return x.binding == a.vb_slot; }))
            vbind.push_back({a.vb_slot, stride, a.index_vgpr == 0 ? VK_VERTEX_INPUT_RATE_VERTEX : VK_VERTEX_INPUT_RATE_INSTANCE});
        vattr.push_back({a.location, a.vb_slot, f, a.offset});
    }
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vi.vertexBindingDescriptionCount = uint32_t(vbind.size());
    vi.pVertexBindingDescriptions = vbind.data();
    vi.vertexAttributeDescriptionCount = uint32_t(vattr.size());
    vi.pVertexAttributeDescriptions = vattr.data();
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = topo;
    // strips are cut with the reset index (0xFFFF / 0xFFFFFFFF), as the engine sets up
    // VGT_MULTI_PRIM_IB_RESET_EN: without it the cut is drawn as a vertex far away (streaks)
    ia.primitiveRestartEnable = topo == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP || topo == VK_PRIMITIVE_TOPOLOGY_LINE_STRIP ||
                                topo == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = opt.no_cull ? VK_CULL_MODE_NONE : VkCullModeFlags(st8.cull);
    rs.frontFace = VkFrontFace(st8.front_face);
    rs.depthBiasEnable = st8.depth_bias;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    if (depth) {
        ds.depthTestEnable = st8.depth_test;
        ds.depthWriteEnable = st8.depth_write;
        ds.depthCompareOp = VkCompareOp(st8.depth_compare);
        ds.stencilTestEnable = depth->stencil && st8.stencil_test;
        auto face = [](const RenderState::Face& f) {
            VkStencilOpState s{};
            s.failOp = VkStencilOp(f.fail), s.passOp = VkStencilOp(f.pass), s.depthFailOp = VkStencilOp(f.depth_fail);
            s.compareOp = VkCompareOp(f.compare);
            s.compareMask = s.writeMask = 0xFF;
            return s;
        };
        ds.front = face(st8.front), ds.back = face(st8.back);
    }
    VkPipelineColorBlendAttachmentState cb[8]{};
    VkFormat cfmt[8]{};
    uint32_t ncolor = 0;
    for (uint32_t i = 0; i < 8; ++i) {
        if (colors[i]) ncolor = i + 1;
        cfmt[i] = colors[i] ? colors[i]->format : VK_FORMAT_UNDEFINED;
        auto& a = cb[i];
        a.colorWriteMask = (st8.write_mask >> (4 * i)) & 0xF;
        if (i < 4 && st8.blend && colors[i] && !is_int_format(colors[i]->format) &&
            (format_props(colors[i]->format).optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT)) {
            a.blendEnable = VK_TRUE;
            a.srcColorBlendFactor = VkBlendFactor(st8.color_src), a.dstColorBlendFactor = VkBlendFactor(st8.color_dst);
            a.colorBlendOp = VkBlendOp(st8.color_op);
            a.srcAlphaBlendFactor = VkBlendFactor(st8.alpha_src), a.dstAlphaBlendFactor = VkBlendFactor(st8.alpha_dst);
            a.alphaBlendOp = VkBlendOp(st8.alpha_op);
        }
    }
    VkPipelineColorBlendStateCreateInfo cbs{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cbs.attachmentCount = ncolor;
    cbs.pAttachments = cb;
    const VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_STENCIL_REFERENCE,
                                  VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK, VK_DYNAMIC_STATE_STENCIL_WRITE_MASK,
                                  VK_DYNAMIC_STATE_DEPTH_BIAS};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dy.dynamicStateCount = 6;
    dy.pDynamicStates = dyn;
    VkPipelineRenderingCreateInfo rci{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rci.colorAttachmentCount = ncolor;
    rci.pColorAttachmentFormats = cfmt;
    rci.depthAttachmentFormat = depth ? depth->format : VK_FORMAT_UNDEFINED;
    rci.stencilAttachmentFormat = depth && depth->stencil ? depth->format : VK_FORMAT_UNDEFINED;
    VkGraphicsPipelineCreateInfo gci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rci};
    gci.stageCount = nstages;
    gci.pStages = stages;
    gci.pVertexInputState = &vi;
    gci.pInputAssemblyState = &ia;
    gci.pViewportState = &vp;
    gci.pRasterizationState = &rs;
    gci.pMultisampleState = &ms;
    gci.pDepthStencilState = &ds;
    gci.pColorBlendState = &cbs;
    gci.pDynamicState = &dy;
    gci.layout = pipe_layout;

    // The spec this pipeline is remembered by (warmed at load on later runs), recorded once it builds.
    DiskPipeSpec sp{};
    sp.vs_hash = shader_code_hash(dr.vs, true, dr.shader_res[0]);
    sp.ps_hash = dr.ps ? shader_code_hash(dr.ps, false, dr.shader_res[1]) : 0;
    sp.tex_sig[0] = dr.tex_sig[0] & shader_tex_mask64(dr.vs, true, dr.shader_res[0]);
    sp.tex_sig[1] = dr.ps ? (dr.tex_sig[1] & shader_tex_mask64(dr.ps, false, dr.shader_res[1])) : 0;
    sp.vb_sig = dr.vb_sig;
    for (int i = 0; i < 16; ++i) {
        sp.vb_stride[i] = uint16_t(dr.vb[i].stride);
        sp.vb_format[i] = uint8_t(dr.vb[i].dfmt | dr.vb[i].nfmt << 4);
    }
    sp.state = st8;
    for (int i = 0; i < 8; ++i) sp.color_fmt[i] = uint16_t(colors[i] ? colors[i]->format : 0);
    sp.depth_fmt = uint16_t(depth ? depth->format : 0);
    sp.depth_stencil = uint8_t(depth && depth->stencil ? 1 : 0);
    for (int s = 0; s < 2; ++s) {
        const uint64_t m64 = s ? (dr.ps ? shader_tex_mask64(dr.ps, false, dr.shader_res[1]) : 0) : shader_tex_mask64(dr.vs, true, dr.shader_res[0]);
        for (int i = 0; i < 16; ++i)
            sp.tex_dk[s][i] = ((m64 >> (i * 4)) & 0xF) ? dr.tex_dk[s][i] : 0;
    }

    // Everything the create call reads, copied into the job: it may run on a compile thread.
    auto job = std::make_shared<PipelineJob>();
    job->p = p.get();
    std::copy(stages, stages + nstages, job->stages);
    job->nstages = nstages;
    job->vbind = std::move(vbind);
    job->vattr = std::move(vattr);
    job->vi = vi, job->ia = ia, job->vp = vp, job->rs = rs, job->ms = ms, job->ds = ds, job->cbs = cbs, job->rci = rci;
    std::copy(cb, cb + 8, job->cb);
    std::copy(cfmt, cfmt + 8, job->cfmt);
    std::copy(dyn, dyn + 6, job->dyn);
    job->gci = gci;
    job->spec = sp;
    job->vs_obj = dr.vs, job->ps_obj = dr.ps, job->prim = dr.prim, job->ncolor = ncolor;
    job->vs_shader = vs, job->ps_shader = ps;
    ++st.pipelines;
    Pipeline* out = p.get();
    out->job = job;
    pipelines[key] = std::move(p);
    {
        std::lock_guard lk(compile_m);
        compile_queue.push_back(std::move(job));
        compiles_queued.fetch_add(1, std::memory_order_relaxed);
    }
    compile_cv.notify_one();
    return out;
}


void Renderer::start_compile_threads() {
    const unsigned hw = std::max(2u, std::thread::hardware_concurrency());
    const unsigned n = std::clamp(hw / 4, 1u, 4u);
    for (unsigned i = 0; i < n; ++i) {
        compile_threads.emplace_back([this] { compile_thread(); });
        compile_threads.back().detach();  // (they live as long as the device)
    }
    log("native renderer: %u pipeline compile threads", n);
}

void Renderer::compile_thread() {
    for (;;) {
        std::shared_ptr<PipelineJob> j;
        {
            std::unique_lock lk(compile_m);
            compile_cv.wait(lk, [&] { return !compile_queue.empty(); });
            j = std::move(compile_queue.front());
            compile_queue.pop_front();
        }
        if (!j->optimise && j->p->claimed.exchange(true, std::memory_order_acq_rel)) continue;  // a draw built it (and counted it)
        build_pipeline(*j);
    }
}

VkPipeline Renderer::library(uint64_t key, const std::function<VkPipeline()>& make) {
    Lib* l;
    {
        std::lock_guard lk(libs_m);
        auto& e = libs[key];
        if (!e) e = std::make_unique<Lib>();
        l = e.get();
    }
    std::lock_guard lk(l->m);
    if (!l->done) {
        const auto t0 = std::chrono::steady_clock::now();
        l->p = make();
        t_libs += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
        ++libs_built;
        l->done = true;
    }
    return l->p;
}

// The shader parts depend on their shader only (all their other state is dynamic or fixed), so they can be
// built before any draw uses them (precompile_shader).
VkPipeline Renderer::vertex_library(VkShaderModule vs, VkShaderModule gs) {
    return library(mix(mix(0x5052, uint64_t(vs)), uint64_t(gs)), [&] {
        static const VkDynamicState d[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_BIAS,
                                           VK_DYNAMIC_STATE_CULL_MODE, VK_DYNAMIC_STATE_FRONT_FACE, VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE};
        VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dy.dynamicStateCount = 6, dy.pDynamicStates = d;
        VkPipelineShaderStageCreateInfo st2[2]{{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                               {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
        st2[0].stage = VK_SHADER_STAGE_VERTEX_BIT, st2[0].module = vs, st2[0].pName = "main";
        uint32_t n = 1;
        if (gs) st2[1].stage = VK_SHADER_STAGE_GEOMETRY_BIT, st2[1].module = gs, st2[1].pName = "main", n = 2;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.lineWidth = 1.0f;
        VkGraphicsPipelineLibraryCreateInfoEXT li{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_LIBRARY_CREATE_INFO_EXT};
        li.flags = VK_GRAPHICS_PIPELINE_LIBRARY_PRE_RASTERIZATION_SHADERS_BIT_EXT;
        VkGraphicsPipelineCreateInfo g{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &li};
        g.flags = VK_PIPELINE_CREATE_LIBRARY_BIT_KHR | VK_PIPELINE_CREATE_RETAIN_LINK_TIME_OPTIMIZATION_INFO_BIT_EXT;
        g.layout = pipe_layout;
        g.stageCount = n, g.pStages = st2;
        g.pViewportState = &vp, g.pRasterizationState = &rs, g.pDynamicState = &dy;
        VkPipeline p = VK_NULL_HANDLE;
        return vkCreateGraphicsPipelines(ctx.device, pcache, 1, &g, nullptr, &p) == VK_SUCCESS ? p : VkPipeline(VK_NULL_HANDLE);
    });
}

VkPipeline Renderer::fragment_library(VkShaderModule ps) {
    return library(mix(0x4653, uint64_t(ps)), [&] {
        static const VkDynamicState d[] = {VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK,
                                           VK_DYNAMIC_STATE_STENCIL_WRITE_MASK, VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE,
                                           VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP,
                                           VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE, VK_DYNAMIC_STATE_STENCIL_OP};
        VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dy.dynamicStateCount = 8, dy.pDynamicStates = d;
        VkPipelineShaderStageCreateInfo stg{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        stg.stage = VK_SHADER_STAGE_FRAGMENT_BIT, stg.module = ps, stg.pName = "main";
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkGraphicsPipelineLibraryCreateInfoEXT li{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_LIBRARY_CREATE_INFO_EXT};
        li.flags = VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_SHADER_BIT_EXT;
        VkGraphicsPipelineCreateInfo g{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &li};
        g.flags = VK_PIPELINE_CREATE_LIBRARY_BIT_KHR | VK_PIPELINE_CREATE_RETAIN_LINK_TIME_OPTIMIZATION_INFO_BIT_EXT;
        g.layout = pipe_layout;
        if (ps) g.stageCount = 1, g.pStages = &stg;
        g.pDepthStencilState = &ds, g.pMultisampleState = &ms, g.pDynamicState = &dy;
        VkPipeline p = VK_NULL_HANDLE;
        return vkCreateGraphicsPipelines(ctx.device, pcache, 1, &g, nullptr, &p) == VK_SUCCESS ? p : VkPipeline(VK_NULL_HANDLE);
    });
}

// Ahead of time (first launch): translate a shader read from the packages and compile its library.
void Renderer::precompile_shader(const uint8_t* obj, bool vs) {
    std::unique_ptr<Shader> own;
    {
        std::lock_guard lk(pipe_m);
        Draw d{};
        d.kind = Draw::Indexed;
        (vs ? d.vs : d.ps) = obj;  // (a pixel shader with no vertex shader: parameters by semantic)
        gcn::TexDim dims[16];
        uint8_t kinds[16] = {};
        for (auto& x : dims) x = gcn::TexDim::Tex2D;
        shader(d, vs, dims, kinds, 0, 0, 0, &own);
        // the object is the caller's copy: forget everything keyed by its address
        const uint64_t ok = shader_object_key(obj, vs, 0);
        if (auto it = obj_code_hash.find(ok); it != obj_code_hash.end()) {
            hash_to_obj.erase(mix(it->second, vs));
            obj_code_hash.erase(it);
        }
        if (shader_disk_new.size() > (16u << 20) && !pcache_writing.load()) save_pipeline_cache();
    }
    if (!own || !own->ok) return;  // (or a draw already uses it: then it is compiled already)
    // Compiled into the driver's pipeline cache, then let go: nothing of the ~26,000 shaders stays in memory
    // (the translation is in the shader cache, the compiled library in the pipeline cache; a draw that needs
    // it later builds it again from those, quickly).
    const uint64_t lkey = vs ? mix(mix(0x5052, uint64_t(own->module)), 0) : mix(0x4653, uint64_t(own->module));
    if (vs) vertex_library(own->module, VK_NULL_HANDLE);
    else fragment_library(own->module);
    std::unique_ptr<Lib> lib;
    {
        std::lock_guard lk(libs_m);
        if (auto it = libs.find(lkey); it != libs.end()) lib = std::move(it->second), libs.erase(it);
    }
    if (lib && lib->p) vkDestroyPipeline(ctx.device, lib->p, nullptr);
    vkDestroyShaderModule(ctx.device, own->module, nullptr);
    ++precompiled;
}

// The four parts of a pipeline, each a library keyed by only what it depends on, linked into the pipeline.
// Render state other than blending is dynamic (set per draw), so it does not create parts.
VkResult Renderer::link_pipeline(PipelineJob& j, VkPipeline& out) {
    auto lib_ci = [&](VkGraphicsPipelineLibraryFlagsEXT part, VkGraphicsPipelineLibraryCreateInfoEXT& li,
                      VkGraphicsPipelineCreateInfo& g, const void* next) {
        li = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_LIBRARY_CREATE_INFO_EXT};
        li.pNext = next;
        li.flags = part;
        g = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        g.pNext = &li;
        g.flags = VK_PIPELINE_CREATE_LIBRARY_BIT_KHR | VK_PIPELINE_CREATE_RETAIN_LINK_TIME_OPTIMIZATION_INFO_BIT_EXT;
        g.layout = pipe_layout;
    };
    auto create = [&](const VkGraphicsPipelineCreateInfo& g) {
        VkPipeline p = VK_NULL_HANDLE;
        if (vkCreateGraphicsPipelines(ctx.device, pcache, 1, &g, nullptr, &p) != VK_SUCCESS) return VkPipeline(VK_NULL_HANDLE);
        return p;
    };
    if (!j.libs[0]) {  // vertex input: bindings, attributes, topology
        uint64_t k = mix(0x5649, hash_bytes(j.vbind.data(), j.vbind.size() * sizeof(j.vbind[0])));
        k = mix(mix(k, hash_bytes(j.vattr.data(), j.vattr.size() * sizeof(j.vattr[0]))), uint64_t(j.ia.topology) << 1 | j.ia.primitiveRestartEnable);
        j.libs[0] = library(k, [&] {
            VkGraphicsPipelineLibraryCreateInfoEXT li;
            VkGraphicsPipelineCreateInfo g;
            lib_ci(VK_GRAPHICS_PIPELINE_LIBRARY_VERTEX_INPUT_INTERFACE_BIT_EXT, li, g, nullptr);
            g.pVertexInputState = &j.vi;
            g.pInputAssemblyState = &j.ia;
            return create(g);
        });
    }
    if (!j.libs[1]) {  // pre-rasterization: the vertex shader (and the rect-list geometry shader)
        const VkShaderModule gs = j.nstages > 1 && j.stages[j.nstages - 1].stage == VK_SHADER_STAGE_GEOMETRY_BIT ? j.stages[j.nstages - 1].module : VK_NULL_HANDLE;
        j.libs[1] = vertex_library(j.stages[0].module, gs);
    }
    if (!j.libs[2]) {  // fragment shader (none for depth-only draws)
        const bool has_ps = j.nstages > 1 && j.stages[1].stage == VK_SHADER_STAGE_FRAGMENT_BIT;
        j.libs[2] = fragment_library(has_ps ? j.stages[1].module : VK_NULL_HANDLE);
    }
    if (!j.libs[3]) {  // fragment output: target formats and blending
        uint64_t k = mix(0x464F, hash_bytes(j.cfmt, sizeof j.cfmt));
        k = mix(mix(k, hash_bytes(j.cb, sizeof(j.cb[0]) * j.cbs.attachmentCount)), uint64_t(j.rci.depthAttachmentFormat) << 32 | j.rci.stencilAttachmentFormat);
        k = mix(k, j.rci.colorAttachmentCount);
        j.libs[3] = library(k, [&] {
            VkGraphicsPipelineLibraryCreateInfoEXT li;
            VkGraphicsPipelineCreateInfo g;
            lib_ci(VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_OUTPUT_INTERFACE_BIT_EXT, li, g, &j.rci);
            g.pColorBlendState = &j.cbs;
            g.pMultisampleState = &j.ms;
            return create(g);
        });
    }
    for (VkPipeline l : j.libs)
        if (!l) return VK_ERROR_INITIALIZATION_FAILED;
    VkPipelineLibraryCreateInfoKHR lk{VK_STRUCTURE_TYPE_PIPELINE_LIBRARY_CREATE_INFO_KHR};
    lk.libraryCount = 4, lk.pLibraries = j.libs;
    VkGraphicsPipelineCreateInfo g{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &lk};
    g.flags = j.optimise ? VK_PIPELINE_CREATE_LINK_TIME_OPTIMIZATION_BIT_EXT : 0;
    g.layout = pipe_layout;
    const auto t0 = std::chrono::steady_clock::now();
    const VkResult r = vkCreateGraphicsPipelines(ctx.device, pcache, 1, &g, nullptr, &out);
    const uint64_t ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
    if (j.optimise) ++optimised, t_optimise += ns;
    else ++links, t_link += ns;
    return r;
}

void Renderer::build_pipeline(PipelineJob& jr) {
    PipelineJob* const j = &jr;
    {
        // re-point the create call at the job's own copies
        j->vi.pVertexBindingDescriptions = j->vbind.data();
        j->vi.vertexBindingDescriptionCount = uint32_t(j->vbind.size());
        j->vi.pVertexAttributeDescriptions = j->vattr.data();
        j->vi.vertexAttributeDescriptionCount = uint32_t(j->vattr.size());
        j->cbs.pAttachments = j->cb;
        j->dy = VkPipelineDynamicStateCreateInfo{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        j->dy.dynamicStateCount = 6;
        j->dy.pDynamicStates = j->dyn;
        j->rci.pColorAttachmentFormats = j->cfmt;
        j->gci.pNext = &j->rci;
        j->gci.stageCount = j->nstages;
        j->gci.pStages = j->stages;
        j->gci.pVertexInputState = &j->vi;
        j->gci.pInputAssemblyState = &j->ia;
        j->gci.pViewportState = &j->vp;
        j->gci.pRasterizationState = &j->rs;
        j->gci.pMultisampleState = &j->ms;
        j->gci.pDepthStencilState = &j->ds;
        j->gci.pColorBlendState = &j->cbs;
        j->gci.pDynamicState = &j->dy;
        VkPipeline pipe = VK_NULL_HANDLE;
        const auto build0 = std::chrono::steady_clock::now();
        const VkResult r = link_pipeline(*j, pipe);
        st.t_pipeline_build += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - build0).count());
        if (j->optimise) {  // the optimised build replaces the fast-linked pipeline (or is dropped on failure)
            if (r == VK_SUCCESS) j->p->pipeline.store(pipe, std::memory_order_release);
            return;
        }
        if (r != VK_SUCCESS) {
            static std::atomic<int> logged{0};
            if (logged++ < 20)
                log("native renderer: pipeline creation failed (%d): vs %p ps %p prim %u, %u vertex inputs, %u colour targets",
                    int(r), (const void*)j->vs_obj, (const void*)j->ps_obj, j->prim, uint32_t(j->vattr.size()), j->ncolor);
            if (const char* dir = std::getenv("D1_NG_DUMP_FAILED")) {  // the SPIR-V, for spirv-val
                char path[512];
                for (int k = 0; k < 2; ++k) {
                    const Shader* sh = k ? j->ps_shader : j->vs_shader;
                    if (!sh) continue;
                    std::snprintf(path, sizeof path, "%s/%s_%p.spv", dir, k ? "ps" : "vs", (const void*)(k ? j->ps_obj : j->vs_obj));
                    if (FILE* f = std::fopen(path, "wb")) {
                        std::fwrite(sh->res.spirv.data(), 4, sh->res.spirv.size(), f);
                        std::fclose(f);
                    }
                }
            }
            j->p->status.store(Pipeline::Failed, std::memory_order_release);
        } else {
            j->p->pipeline.store(pipe, std::memory_order_release);
            j->p->status.store(Pipeline::Ready, std::memory_order_release);
            {  // then the optimised one, in the background (lowest priority: the end of the queue)
                auto opt_job = std::make_shared<PipelineJob>(*j);
                opt_job->optimise = true;
                std::lock_guard qk(compile_m);
                compile_queue.push_back(std::move(opt_job));
            }
            compile_cv.notify_one();
            std::lock_guard lk(pipe_m);  // remember the spec for the next run's warm-up
            pipelines_built.fetch_add(1, std::memory_order_relaxed);
            const uint64_t sh = hash_bytes(&j->spec, sizeof j->spec);
            if (pipe_spec_hashes.insert(sh).second) {
                pipe_specs.push_back(j->spec);
                spec_warmed.push_back(1);
            }
        }
        compiles_queued.fetch_sub(1, std::memory_order_relaxed);
    }
}

void Renderer::end_pass() {
    if (!rc().in_pass) return;
    if (rc().pass_secondary) {  // its query was begun outside the pass
        vkCmdEndRendering(rc().cmd);
        q_end();
    } else {
        q_end();
        vkCmdEndRendering(rc().cmd);
    }
    rc().in_pass = false, rc().pass_secondary = false;
    ++pass_ends;
    for (Image* x : rc().pass_color)
        if (x && std::find(rc().att_written.begin(), rc().att_written.end(), x) == rc().att_written.end()) rc().att_written.push_back(x);
    if (Image* x = rc().pass_depth; x && std::find(rc().att_written.begin(), rc().att_written.end(), x) == rc().att_written.end())
        rc().att_written.push_back(x);
    rc().pass_ro.clear();
    rc().pass_ro_depth.clear();
    if (rc().pass_meta >= 0) {
        Sub& tsb = subs[rc().cur];
        vkCmdWriteTimestamp2(rc().cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, tsb.passpool, uint32_t(2 * rc().pass_meta + 1));
        tsb.passes[size_t(rc().pass_meta)].ended = true;
        rc().pass_meta = -1;
    }
    if (rc().full_due) {  // (an everything-flush inside the pass, with only this command buffer's draws before it)
        attachment_barrier(true);
        rc().full_due = false, rc().unflushed.clear(), rc().flush_due.clear();
        return;
    }
    attachment_barrier(false, &rc().flush_due);
    for (Image* x : rc().flush_due) {
        auto& u = rc().unflushed;
        u.erase(std::remove(u.begin(), u.end(), x), u.end());
    }
    rc().flush_due.clear();
}
// A render-pass instance's end: its attachment writes and load/store operations ordered before the
// next pass's, and visible to the renderer's own copies (snapshots, target copies, present). Shader
// reads of what a pass rendered wait for the engine's flush of that target (flush_targets): the
// images in `readable` here, or, with `everything` (a gpu_flush_wait inside the pass), every
// attachment write so far.
void Renderer::attachment_barrier(bool everything, const std::vector<Image*>* readable) {
    constexpr VkPipelineStageFlags2 att_stages = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT |
                                                 VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                                                 VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    constexpr VkAccessFlags2 att_writes = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    constexpr VkPipelineStageFlags2 read_stages = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    constexpr VkAccessFlags2 reads = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
    VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    mb.srcStageMask = att_stages;
    mb.srcAccessMask = att_writes;
    mb.dstStageMask = att_stages | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT | (everything ? read_stages : 0);
    mb.dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT |
                       VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                       VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT | (everything ? reads : 0);
    VkImageMemoryBarrier2 ib[16];
    uint32_t n = 0;
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = everything ? 1 : 0;
    di.pMemoryBarriers = &mb;
    auto flush = [&] {
        di.imageMemoryBarrierCount = n;
        di.pImageMemoryBarriers = ib;
        vkCmdPipelineBarrier2(rc().cmd, &di);
        di.memoryBarrierCount = 0, n = 0;
    };
    if (!everything && readable)
        for (Image* x : *readable) {
            VkImageMemoryBarrier2& b = ib[n++];
            b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            b.srcStageMask = att_stages, b.srcAccessMask = att_writes;
            b.dstStageMask = read_stages | att_stages | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
            b.dstAccessMask = reads | mb.dstAccessMask;  // (shader reads, and whatever order_attachments orders)
            auto& aw = rc().att_written;
            aw.erase(std::remove(aw.begin(), aw.end(), x), aw.end());
            b.oldLayout = b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
            b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.image = x->image;
            b.subresourceRange = {VkImageAspectFlags(x->depth ? (VK_IMAGE_ASPECT_DEPTH_BIT | (x->stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0))
                                                               : VK_IMAGE_ASPECT_COLOR_BIT),
                                  0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
            if (n == 16) flush();
        }
    if (di.memoryBarrierCount || n) flush();
    if (everything) rc().att_written.clear();
}

// What ended passes wrote to these images, ordered before what comes next: a pass attaching one (its
// loads, writes and the tests), a copy reading or writing it. Passes without a shared attachment
// are not ordered against each other: they may overlap on the GPU.
void Renderer::order_attachments(Image* const* imgs, size_t count) {
    auto& aw = rc().att_written;
    if (aw.empty()) return;
    VkImageMemoryBarrier2 ib[9];
    uint32_t n = 0;
    for (size_t i = 0; i < count; ++i) {
        Image* x = imgs[i];
        if (!x) continue;
        auto it = std::find(aw.begin(), aw.end(), x);
        if (it == aw.end()) continue;
        aw.erase(it);
        VkImageMemoryBarrier2& b = ib[n++];
        b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                         VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
        b.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        b.dstStageMask = b.srcStageMask | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        b.dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT |
                          VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                          VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
        b.oldLayout = b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = x->image;
        b.subresourceRange = {VkImageAspectFlags(x->depth ? (VK_IMAGE_ASPECT_DEPTH_BIT | (x->stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0))
                                                           : VK_IMAGE_ASPECT_COLOR_BIT),
                              0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
        if (n == 9) break;
    }
    if (!n) return;
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.imageMemoryBarrierCount = n;
    di.pImageMemoryBarriers = ib;
    vkCmdPipelineBarrier2(rc().cmd, &di);
    attach_orders += n;
}

// The image an engine flush names (its record's, or a display buffer's); none when nothing has
// rendered it natively.
Image* Renderer::flushed_image(const uint32_t* regs, bool depth) {
    auto it = rec_targets.find(reg_key(regs, depth));
    if (it != rec_targets.end()) return it->second;
    if (depth) return nullptr;
    Image** d = display_target(uint64_t(regs[0]) << 8);
    return d ? *d : nullptr;
}

// flush_render_targets / resolve_depth: what the named targets' passes rendered becomes readable by
// what follows. A target of the open pass becomes readable at that pass's end; one rendered by an
// earlier pass of this command buffer gets its barrier now (the open pass ends first: Vulkan has no
// barrier inside a render pass instance). One with nothing rendered since this command buffer's last
// full barrier is readable already.
void Renderer::flush_targets(const Draw& d) {
    Image* imgs[5];
    int n = 0;
    for (int i = 0; i < 5; ++i) {
        if (!(d.sync_mask >> i & 1)) continue;
        Image* x = i < 4 ? flushed_image(d.color[i], false) : flushed_image(d.depth, true);
        if (!x) { ++flush_no_image; continue; }
        auto& u = rc().unflushed;
        if (std::find(u.begin(), u.end(), x) == u.end()) { ++flush_clean; continue; }
        bool attached = rc().in_pass && (x == rc().pass_depth || std::find(rc().pass_color, rc().pass_color + 8, x) != rc().pass_color + 8);
        if (attached) {
            if (std::find(rc().flush_due.begin(), rc().flush_due.end(), x) == rc().flush_due.end()) rc().flush_due.push_back(x);
            ++flush_at_pass_end;
            continue;
        }
        imgs[n++] = x;
    }
    if (!n) return;
    if (rc().in_pass) ++flush_split_pass, end_pass();
    std::vector<Image*> now(imgs, imgs + n);
    // (the attachment barrier's memory part repeats what the last pass end did: harmless, and keeps one path)
    attachment_barrier(false, &now);
    for (Image* x : now) {
        auto& u = rc().unflushed;
        u.erase(std::remove(u.begin(), u.end(), x), u.end());
    }
    flush_now += n;
}

// ---------------------------------------------------------------------------- parallel recording
void Renderer::start_workers() {
    for (uint32_t i = 0; i < rec_threads; ++i)
        wk.threads.emplace_back([this] {
            for (;;) {
                std::function<void()> job;
                {
                    std::unique_lock lk(wk.m);
                    wk.cv.wait(lk, [&] { return wk.quit || !wk.jobs.empty(); });
                    if (wk.quit) return;
                    job = std::move(wk.jobs.back());
                    wk.jobs.pop_back();
                }
                job();
                std::lock_guard lk(wk.m);
                if (--wk.pending == 0) wk.done_cv.notify_all();
            }
        });
}

// A secondary command buffer from worker slot `w`'s pool for the current submission (pools
// are per worker slot: command pools are not thread-safe; reset when the submission is reused).
VkCommandBuffer Renderer::secondary(uint32_t w) {
    Sub& sb = subs[rc().cur];
    auto& sc = sb.sec[w];
    if (!sc.pool) {
        VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pci.queueFamilyIndex = ctx.queue_family;
        if (vkCreateCommandPool(ctx.device, &pci, nullptr, &sc.pool) != VK_SUCCESS) return VK_NULL_HANDLE;
    }
    if (sc.used == sc.cbs.size()) {
        VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cai.commandPool = sc.pool;
        cai.level = VK_COMMAND_BUFFER_LEVEL_SECONDARY;
        cai.commandBufferCount = 1;
        VkCommandBuffer cb = VK_NULL_HANDLE;
        if (vkAllocateCommandBuffers(ctx.device, &cai, &cb) != VK_SUCCESS) return VK_NULL_HANDLE;
        sc.cbs.push_back(cb);
    }
    return sc.cbs[sc.used++];
}


// GCN reads a render target that the same pass renders into from memory, as it was before the
// pass (the color / depth caches are not coherent with texture reads; the engine relies on
// it: decals and lighting sample the G-buffer and depth they draw into). In Vulkan that is a
// feedback loop with undefined results - garbage that changes every frame on real GPUs
// (Intel's compressed depth and color most of all). Such attachments are copied before the
// pass and the draws sample the copy.
// Each run of draws into the same targets passes here before it is recorded. A sampled
// attachment the run does not write is read in place (Vulkan allows reading an attachment
// that no command of the render pass instance writes; the pass is split when a later run
// writes it, or when an earlier one did). One the run writes too is copied first, and the
// draws read the copy.
// Which render target a non-engine T# samples, and the stencil target at its address, from this
// thread's cache: valid while the target tables have not changed (target_views_gen) and, when the
// answer depended on which aliased target is current (target_for's fallback, stencil), until a
// rebind at that address (rebind_of). fill: look it up in the tables (renderer lock held); otherwise
// false on a miss.
bool Renderer::sampled_target(const uint32_t* t, uintptr_t rt, bool fill, Image*& target, Image*& stencil) {
    if (rt) {  // (the record's target, taken at the draw call)
        target = reinterpret_cast<Image*>(rt & ~uintptr_t(2));
        stencil = rt & 2 ? target : nullptr;
        return true;
    }
    struct Entry { uint64_t key = 0, tg = 0; uint32_t rg = 0; uint32_t words[8]{}; Image* target = nullptr; Image* stencil = nullptr; bool order = false; const Renderer* owner = nullptr; };
    static thread_local std::unique_ptr<Entry[]> cache_ptr;
    if (!cache_ptr) cache_ptr = std::make_unique<Entry[]>(1024);
    const uint64_t key = hash_bytes(t, 32) | 1;
    Entry& e = cache_ptr[key & 1023];
    const uint64_t tg = target_views_gen.load(std::memory_order_acquire);
    const uint32_t rg = rebind_of((uint64_t(t[0]) | uint64_t(t[1] & 0xFF) << 32) << 8);
    if (e.owner == this && e.key == key && e.tg == tg && (!e.order || e.rg == rg) && std::memcmp(e.words, t, 32) == 0) {
        target = e.target, stencil = e.stencil;
        return true;
    }
    (void)fill;
    target = stencil = nullptr;  // (no render target: a texture the CPU writes)
    return true;
}

// Whether a pixel shader's reads of texture slot `slot` (which samples the colour attachment img) are reads of
// its own pixel: the shader proves it (gcn::Result::own_pixel_mask) and its constants are 1/width and 1/height
// (or 1.0) of the image as the draw binds them, and the slot's view is the image as it is (2D, level 0, float,
// no swizzle), so that the attachment read in place gives exactly what the sample would.
bool Renderer::own_pixel_slot(const Draw& dr, uint32_t slot, Image* img) {
    gcn::TexDim dims[16];
    uint8_t kinds[16] = {};
    for (auto& d : dims) d = gcn::TexDim::Tex2D;
    Shader* sh = nullptr;
    if (dr.ps) {
        std::lock_guard pl(pipe_m);  // (shader() is called with pipe_m held; it lets it go while translating)
        sh = shader(dr, false, dims, kinds);
    }
    if (!sh || !sh->ok) return ++local_read_no[0], false;
    if (!(sh->res.own_pixel_mask >> slot & 1)) return ++local_read_no[1], false;
    const auto& op = sh->res.own_pixel[slot];
    if (op.want) {
        const Draw::Cb& c = dr.cb[1][op.cb & 15];
        if (c.addr < 0x10000 || uint64_t(std::max(op.dword[0], op.dword[1])) * 4 + 4 > c.size) return ++local_read_no[2], false;
        float k[2];
        for (int i = 0; i < 2; ++i) std::memcpy(&k[i], reinterpret_cast<const void*>(c.addr + uint64_t(op.dword[i]) * 4), 4);
        const double size[2] = {double(img->w), double(img->h)};
        for (int i = 0; i < 2; ++i) {
            // 1/size: the sample lands within 1/512 of a texel of its centre at the far edge (the weights the
            // console's filtering resolves), so it reads exactly the texel
            const bool ok = op.want == 2 ? k[i] == 1.0f : std::fabs(double(k[i]) * size[i] - 1.0) * size[i] < 1.0 / 512;
            if (!ok) return ++local_read_no[2], false;
        }
    }
    const auto ts = fmt::decode_tsharp(dr.tex[1][slot]);
    if (ts.type != 9 || ts.base_level != 0 || ts.nfmt == 4 || ts.nfmt == 5 || img->is3d || img->layers > 1)
        return ++local_read_no[3], false;
    VkComponentSwizzle comp[4] = {swz(ts.dst_sel & 7), swz(ts.dst_sel >> 3 & 7), swz(ts.dst_sel >> 6 & 7), swz(ts.dst_sel >> 9 & 7)};
    if (img->swap == 1)
        for (auto& c : comp) c = c == VK_COMPONENT_SWIZZLE_R ? VK_COMPONENT_SWIZZLE_B : c == VK_COMPONENT_SWIZZLE_B ? VK_COMPONENT_SWIZZLE_R : c;
    const VkComponentSwizzle id[4] = {VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_G, VK_COMPONENT_SWIZZLE_B, VK_COMPONENT_SWIZZLE_A};
    for (int i = 0; i < 4; ++i)
        if (comp[i] != id[i] && comp[i] != VK_COMPONENT_SWIZZLE_IDENTITY) return ++local_read_no[4], false;
    return true;
}

// A run's samples of the colour attachment img, all local reads? (feedback_snapshots; the lock held)
bool Renderer::local_read_run(const Draw* const* run, size_t n, Image* const* colors, Image* img) {
    uint32_t j = 0;
    while (j < gcn::kMaxLocalReadAttachments && colors[j] != img) ++j;
    if (j == gcn::kMaxLocalReadAttachments || img->depth) return ++local_read_no[5], false;
    std::vector<Recorder::LocalRead> reads;
    for (size_t k = 0; k < n; ++k) {
        const Draw& dr = *run[k];
        for (int st2 = 0; st2 < 2; ++st2)
            for (uint32_t msk = dr.active_tex_mask[st2] & ~dr.native_tex_ready[st2]; msk; msk &= msk - 1) {
                const uint32_t slot = __builtin_ctz(msk);
                if (dr.tex_res[st2][slot] != 0) continue;
                Image *ri = nullptr, *sti = nullptr;
                if (!sampled_target(dr.tex[st2][slot], dr.tex_target[st2][slot], true, ri, sti) || ri != img) continue;
                if (st2 == 0 || sti) return ++local_read_no[6], false;  // (a vertex shader's read, or the stencil)
                if (!own_pixel_slot(dr, slot, img)) return false;
                reads.push_back({&dr, uint8_t(slot), uint8_t(j)});
            }
    }
    if (reads.empty()) return ++local_read_no[7], false;
    rc().local_reads.insert(rc().local_reads.end(), reads.begin(), reads.end());
    ++local_read_runs;
    return true;
}

// The open render pass instance's set 2: its colour attachments 0-3 as input attachments.
VkDescriptorSet Renderer::input_attachment_set(Image* const* colors) {
    if (rc().ia_set) return rc().ia_set;
    Sub& sb = subs[rc().cur];
    VkDescriptorSet set = VK_NULL_HANDLE;
    while (!set) {
        if (sb.pool == sb.pools.size()) {
            VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, 64 * gcn::kMaxLocalReadAttachments};
            VkDescriptorPoolCreateInfo pci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            pci.maxSets = 64, pci.poolSizeCount = 1, pci.pPoolSizes = &ps;
            VkDescriptorPool pool = VK_NULL_HANDLE;
            if (vkCreateDescriptorPool(ctx.device, &pci, nullptr, &pool) != VK_SUCCESS) return VK_NULL_HANDLE;
            sb.pools.push_back(pool);
        }
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = sb.pools[sb.pool], ai.descriptorSetCount = 1, ai.pSetLayouts = &ia_layout;
        if (vkAllocateDescriptorSets(ctx.device, &ai, &set) != VK_SUCCESS) set = VK_NULL_HANDLE, ++sb.pool;
    }
    VkDescriptorImageInfo ii[gcn::kMaxLocalReadAttachments]{};
    VkWriteDescriptorSet w[gcn::kMaxLocalReadAttachments]{};
    uint32_t nw = 0;
    for (uint32_t j = 0; j < gcn::kMaxLocalReadAttachments; ++j) {
        if (!colors[j]) continue;
        ii[nw] = {VK_NULL_HANDLE, attachment_view(colors[j]), VK_IMAGE_LAYOUT_GENERAL};
        w[nw] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, j, 0, 1, VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, &ii[nw], nullptr, nullptr};
        ++nw;
    }
    vkUpdateDescriptorSets(ctx.device, nw, w, 0, nullptr);
    return rc().ia_set = set;
}

// unlocked: called without the renderer lock; returns false, having changed nothing, if a lookup
// misses this thread's cache or the run needs a snapshot (the caller then takes the lock and calls
// again). Otherwise only this list's pass state changes.
bool Renderer::feedback_snapshots(const Draw* const* run, size_t n, Image* const* colors, Image* depth, bool new_pass,
                                  bool unlocked) {
    rc().local_reads.clear();  // (this run's, decided below; a record is reused by later draws)
    static const bool off = [] { const char* v = std::getenv("D1_NG_FEEDBACK_COPY"); return v && std::atoi(v) == 0; }();
    if (off) return true;
    const uint32_t w = run_writes(run, n);
    auto writes = [&](Image* img) -> uint8_t {  // aspects (1 color / depth, 2 stencil) the run writes
        if (img && img == depth) return uint8_t((w >> 8 & 1) | (w >> 9 & 1) << 1);
        uint8_t r = 0;
        for (int i = 0; i < 8; ++i)
            if (img && colors[i] == img && (w >> i & 1)) r = 3;
        return r;
    };
    auto find = [](std::vector<std::pair<Image*, uint8_t>>& v, Image* img) -> uint8_t {
        for (auto& x : v)
            if (x.first == img) return x.second;
        return 0;
    };
    auto put = [](std::vector<std::pair<Image*, uint8_t>>& v, Image* img, uint8_t a) {
        if (!a) return;
        for (auto& x : v)
            if (x.first == img) { x.second |= a; return; }
        v.push_back({img, a});
    };
    struct Need { Image* img; uint8_t asp; };  // asp: 1 color / depth, 2 stencil
    std::vector<Need> need;
    auto add = [&](Image* img, uint8_t asp) {
        for (auto& x : need)
            if (x.img == img) { x.asp |= asp; return; }
        need.push_back({img, asp});
    };
    for (size_t k = 0; k < n; ++k) {
        const Draw& dr = *run[k];
        for (int st2 = 0; st2 < 2; ++st2)
            for (uint32_t msk = dr.active_tex_mask[st2]&~dr.native_tex_ready[st2]; msk; msk &= msk - 1) {
                const uint32_t slot = __builtin_ctz(msk);
                if (dr.tex_res[st2][slot] != 0) continue;  // registered textures are never render targets
                Image *ri = nullptr, *sti = nullptr;
                if (!sampled_target(dr.tex[st2][slot], dr.tex_target[st2][slot], !unlocked, ri, sti)) return false;
                if (depth && depth->stencil && sti == depth) {
                    add(depth, 2);
                    continue;
                }
                if (!ri || ri->is3d || ri->layers > 1) continue;
                bool attached = ri == depth;
                for (int i = 0; i < 8; ++i) attached |= ri == colors[i];
                if (attached) add(ri, 1);
            }
    }
    // An attachment the run samples but does not write (no aspect of it) is read in place, in an
    // instance that writes nothing to it: stored with VK_ATTACHMENT_STORE_OP_NONE, so no store can
    // race with the samples (the spec's "sampling from a read-only attachment"). The others - the run
    // writes what it samples, GCN's read of memory as it was - are copied (snapshots).
    std::vector<Image*> in_place;
    // A depth target whose depth aspect the run samples while it writes only the stencil: Vulkan keeps
    // the two aspects' attachments apart, so the depth aspect is read in place in an instance that
    // writes no depth (its depth attachment stored with VK_ATTACHMENT_STORE_OP_NONE) while the stencil
    // is written as usual. No copy.
    Image* depth_in_place = nullptr;
    for (auto it = need.begin(); it != need.end();)
        if (!writes(it->img)) in_place.push_back(it->img), it = need.erase(it);
        else if (it->img == depth && depth->stencil && it->asp == 1 && writes(depth) == 2)
            depth_in_place = depth, it = need.erase(it);
        else ++it;
    // What is left (a local read to check, or a copy) needs the lock; reading in place changes only this
    // list's own pass state.
    if (unlocked && !need.empty()) return false;
    const uint64_t key = pass_key_of(colors, depth);
    if (rc().in_pass && (new_pass || rc().pass_key != key)) end_pass();  // (begin_pass would; the new instance's tracking starts here)
    const bool same_pass = rc().in_pass;
    // (cleared only here: an instance begun elsewhere - e.g. after an upload ended the pass -
    // keeps what the last one tracked, which can only split more often)
    if (!same_pass) rc().pass_live.clear(), rc().pass_written.clear();
    // the open instance continues with this run: it must not write what was read in place, nor
    // read in place what it wrote
    // A colour attachment the run writes, sampled only by pixel shaders that read their own pixel of it:
    // read in place as an input attachment (a Vulkan 1.4 local read), no copy and no break in the pass.
    for (auto it = need.begin(); it != need.end();) {
        if (it->img != depth && !unlocked && local_read_run(run, n, colors, it->img)) it = need.erase(it);
        else ++it;
    }
    auto ro_now = [&](Image* img) { return std::find(rc().pass_ro.begin(), rc().pass_ro.end(), img) != rc().pass_ro.end(); };
    auto ro_depth_now = [&](Image* img) {
        return std::find(rc().pass_ro_depth.begin(), rc().pass_ro_depth.end(), img) != rc().pass_ro_depth.end();
    };
    if (same_pass) {
        bool split = false;
        for (auto& [img, a] : rc().pass_live) split |= (writes(img) & a) != 0;
        for (Image* img : in_place) split |= !ro_now(img) || (find(rc().pass_written, img) != 0);
        if (depth_in_place) split |= !ro_depth_now(depth_in_place) || (find(rc().pass_written, depth_in_place) & 1);
        for (const Need& x : need)
            if (!(writes(x.img) & x.asp) && (find(rc().pass_written, x.img) & x.asp)) {
                const bool snapped = rc().snap_key == key &&
                                     std::any_of(rc().snaps.begin(), rc().snaps.end(), [&](auto& p) { return p.first == x.img; });
                if (!snapped) split = true;
            }
        if (split) {
            end_pass();
            rc().pass_live.clear();
            rc().pass_written.clear();
        }
    }
    for (Image* img : in_place) {
        put(rc().pass_live, img, 3);
        if (!rc().in_pass && std::find(rc().ro_next.begin(), rc().ro_next.end(), img) == rc().ro_next.end())
            rc().ro_next.push_back(img);
        ++sampled_in_place;
    }
    if (depth_in_place) {
        put(rc().pass_live, depth_in_place, 1);  // (a later run of the instance that writes depth splits it)
        if (!rc().in_pass && std::find(rc().ro_depth_next.begin(), rc().ro_depth_next.end(), depth_in_place) == rc().ro_depth_next.end())
            rc().ro_depth_next.push_back(depth_in_place);
        ++sampled_depth_in_place;
    }
    // A matching attachment set is not sufficient to reuse an old snapshot:
    // a new rendering instance can have newer writes to those same images.
    // Cross-pass reuse must go through the per-command-buffer freshness test.
    std::vector<Need> snap_need;
    const bool keep = rc().in_pass && rc().snap_key == key;
    for (const Need& x : need) {
        const bool copied = keep && std::any_of(rc().snaps.begin(), rc().snaps.end(), [&](auto& p) { return p.first == x.img; });
        // Even a nominally read-only attachment has LOAD/STORE operations
        // in this renderer. Do not sample it in GENERAL while attached.
        (void)copied;
        snap_need.push_back(x);
    }
    auto done = [&] {
        for (Image* img : {colors[0], colors[1], colors[2], colors[3], colors[4], colors[5], colors[6], colors[7], depth})
            if (img) {
                const uint8_t a = writes(img);
                put(rc().pass_written, img, a);
                if(a)mark_target_write(img,a);
            }
    };
    if (snap_need.empty()) {
        if (!keep) rc().snaps.clear(), rc().snap_key = 0;
        return done(), true;
    }
    if (keep && std::all_of(snap_need.begin(), snap_need.end(), [&](const Need& x) {
            return std::any_of(rc().snaps.begin(), rc().snaps.end(), [&](auto& p) { return p.first == x.img; });
        }))
        return done(), true;  // (copied for this pass already: the draws read the pass's starting contents)
    if (keep)
        for (auto& p : rc().snaps)
            if (std::none_of(snap_need.begin(), snap_need.end(), [&](const Need& x) { return x.img == p.first; }))
                snap_need.push_back({p.first, 0});  // (earlier draws of the pass sample these too)
    // snapshots still current in this command buffer need no copy (and no break in the pass)
    std::vector<Image*> copy;
    std::vector<std::pair<Image*, Image*>> snaps;
    for (const Need& x : snap_need) {
        auto f = std::find_if(rc().fresh.begin(), rc().fresh.end(), [&](auto& p) { return p.img == x.img; });
        auto si = snap_img.find(x.img);
        const uint8_t want = x.asp ? x.asp : 3;
        if (f != rc().fresh.end() && si != snap_img.end() && si->second.get() == f->sn && (f->valid & want) == want)
            snaps.push_back({x.img, f->sn}), ++snap_reused;
        else copy.push_back(x.img);
    }
    if (!copy.empty()) {
        end_pass();  // (copies run outside render passes; the next draw begins the pass again)
        flush_uploads();
        for (size_t i = 0; i < copy.size(); i += 9) order_attachments(copy.data() + i, std::min<size_t>(9, copy.size() - i));
        for (Image* img : copy) {
            auto& sn = snap_img[img];
            if (!sn || sn->w != img->w || sn->h != img->h || sn->format != img->format) {
                if (sn) bury(std::move(sn));
                {
                    const UpSlot up = to_upload_slot();  // (shared by every list's snapshots of this target)
                    sn = make_image(img->format, img->w, img->h, 1, 1, 1, false, false, img->depth, img->stencil);
                }
                if(!sn){++snap_failed;continue;}
                sn->base = img->base, sn->swap = img->swap;
            }
            VkImageCopy c{};
            const VkImageAspectFlags asp = img->depth ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT | (img->stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0))
                                                      : VK_IMAGE_ASPECT_COLOR_BIT;
            c.extent = {img->w, img->h, 1};
            // A depth/stencil copy region must select one aspect, not both.
            VkImageCopy regions[2]{};
            uint32_t nr = 0;
            for (VkImageAspectFlagBits aspect : {VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_ASPECT_STENCIL_BIT}) {
                if (!(asp & aspect)) continue;
                c.srcSubresource = c.dstSubresource = {VkImageAspectFlags(aspect), 0, 0, 1};
                regions[nr++] = c;
            }
            vkCmdCopyImage(rc().cmd, img->image, VK_IMAGE_LAYOUT_GENERAL, sn->image, VK_IMAGE_LAYOUT_GENERAL, nr, regions);
            snaps.push_back({img, sn.get()});
            {
                uint8_t asp = 0;
                for (const Need& x : snap_need)
                    if (x.img == img) asp = x.asp ? x.asp : 3;
                if (writes(img) & asp) ++snap_written;
                else if (img == depth) ++snap_ro_depth;  // (samples one aspect, writes the other)
                else ++snap_ro_color;
            }
            wrote_target(img);
            rc().fresh.push_back({img, sn.get(), 3});
            ++snap_copies;
            if (static const bool lg = std::getenv("D1_NG_LOG_SNAPS"); lg)
                if (static uint64_t tot = 0; ++tot >= 1000 && tot < 1080)
                    log("native renderer: snapshot %ux%u fmt %d of %s, run of %zu from ps %#llx, writes %#x", img->w, img->h, int(img->format),
                        img == depth ? "the depth target" : "a color target", n, (unsigned long long)run[0]->ps, w);
        }
        barrier();
    }
    rc().snaps = std::move(snaps);
    rc().snap_key = key;
    done();
    return true;
}

uint32_t Renderer::run_writes(const Draw* const* run, size_t n) {
    uint32_t w = 0;
    for (size_t k = 0; k < n; ++k) {
        const Draw& dr = *run[k];
        const RenderState& rs = render_state_of(dr.state);
        for (int i = 0; i < 8; ++i)
            if (rs.write_mask >> (4 * i) & 0xF) w |= 1u << i;
        if (rs.depth_write) w |= 1u << 8;  // (z write; conservatively even without the z test)
        if (rs.stencil_test && rs.stencil_writes) {  // stencil test: written unless every op keeps or nothing is writable
            uint32_t ref, wm;
            stencil_dynamic(rs, dr.stencil_ref, ref, wm);
            if (wm) w |= 1u << 9;
        }
        if (dr.kind == Draw::Clear || dr.clear_flags) w = 0x3FF;
        if(w==0x3ff)break;
    }
    return w;
}

// A render target sampled as a texture (as texture_view does it), from `img` - the target
// itself or its snapshot - with the channel order of `like`.
ViewHandle Renderer::target_view(Image* img, const Image* like, const uint32_t* t) {
    if (img->depth) return view(img, VK_IMAGE_VIEW_TYPE_2D, {}, 0, true);
    const auto ts = fmt::decode_tsharp(t);
    VkComponentMapping comp{swz(ts.dst_sel & 7), swz(ts.dst_sel >> 3 & 7), swz(ts.dst_sel >> 6 & 7), swz(ts.dst_sel >> 9 & 7)};
    if (like->swap == 1) {
        auto back = [](VkComponentSwizzle s) {
            return s == VK_COMPONENT_SWIZZLE_R ? VK_COMPONENT_SWIZZLE_B : s == VK_COMPONENT_SWIZZLE_B ? VK_COMPONENT_SWIZZLE_R : s;
        };
        comp = {back(comp.r), back(comp.g), back(comp.b), back(comp.a)};
    }
    return view(img, VK_IMAGE_VIEW_TYPE_2D, comp, 0, false);
}

void Renderer::begin_pass(Image* const* colors, Image* depth, bool secondaries) {
    const uint64_t key = pass_key_of(colors, depth);
    if (!secondaries && rc().in_pass && key == rc().pass_key) return;
    if (key != rc().snap_key) rc().snaps.clear(), rc().snap_key = 0;
    end_pass();
    flush_uploads();
    {
        Image* att[9];
        std::copy(colors, colors + 8, att);
        att[8] = depth;
        order_attachments(att, 9);
    }
    // (attachments this instance's draws only sample: see feedback_snapshots; not for secondaries,
    // whose contents are recorded elsewhere)
    rc().pass_ro.clear();
    rc().pass_ro_depth.clear();
    if (!secondaries) rc().pass_ro.swap(rc().ro_next), rc().pass_ro_depth.swap(rc().ro_depth_next);
    rc().ro_next.clear();
    rc().ro_depth_next.clear();
    auto read_only = [&](Image* x) { return std::find(rc().pass_ro.begin(), rc().pass_ro.end(), x) != rc().pass_ro.end(); };
    const bool depth_read_only = depth && (read_only(depth) ||
        std::find(rc().pass_ro_depth.begin(), rc().pass_ro_depth.end(), depth) != rc().pass_ro_depth.end());
    VkRenderingAttachmentInfo ca[8]{};
    uint32_t n = 0, w = UINT32_MAX, h = UINT32_MAX;
    for (uint32_t i = 0; i < 8; ++i) {
        ca[i] = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        if (colors[i]) {
            n = i + 1;
            ca[i].imageView = attachment_view(colors[i]);
            ca[i].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
            ca[i].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            ca[i].storeOp = read_only(colors[i]) ? VK_ATTACHMENT_STORE_OP_NONE : VK_ATTACHMENT_STORE_OP_STORE;
            w = std::min(w, colors[i]->w), h = std::min(h, colors[i]->h);
        }
        rc().pass_color[i] = colors[i];
    }
    VkRenderingAttachmentInfo da{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    VkRenderingAttachmentInfo sa{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};  // (the same view: its stencil aspect)
    if (depth) {
        da.imageView = attachment_view(depth);
        da.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        da.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        sa = da;
        da.storeOp = depth_read_only ? VK_ATTACHMENT_STORE_OP_NONE : VK_ATTACHMENT_STORE_OP_STORE;
        sa.storeOp = read_only(depth) ? VK_ATTACHMENT_STORE_OP_NONE : VK_ATTACHMENT_STORE_OP_STORE;
        w = std::min(w, depth->w), h = std::min(h, depth->h);
    }
    if (w == UINT32_MAX) w = h = 1;
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {w, h}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = n;
    ri.pColorAttachments = ca;
    ri.pDepthAttachment = depth ? &da : nullptr;
    ri.pStencilAttachment = depth && depth->stencil ? &sa : nullptr;
    if (secondaries) {
        // (contents only through vkCmdExecuteCommands; an occlusion query spans the pass from
        // outside, begun before it)
        ri.flags = VK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT;
        if (rc().q_on && rc().q_active < 0 && subs[rc().cur].q_used < kQueries) {
            Sub& sb = subs[rc().cur];
            vkCmdBeginQuery(rc().cmd, sb.qpool, sb.q_used, ctx.occlusion_precise ? VK_QUERY_CONTROL_PRECISE_BIT : 0);
            rc().q_active = int32_t(sb.q_used++);
        }
    }
    rc().pass_meta = -1;
    if (Sub& tsb = subs[rc().cur]; tsb.passpool && tsb.passes.size() < kPassTimings) {
        Sub::PassMeta m;
        m.w = w, m.h = h, m.ncolor = n, m.depth = depth != nullptr;
        for (uint32_t i = 0; i < 8; ++i)
            if (colors[i]) { m.f0 = colors[i]->format; break; }
        rc().pass_meta = int32_t(tsb.passes.size());
        tsb.passes.push_back(m);
        vkCmdWriteTimestamp2(rc().cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, tsb.passpool, uint32_t(2 * rc().pass_meta));
    }
    vkCmdBeginRendering(rc().cmd, &ri);
    rc().in_pass = true;
    rc().ia_set = VK_NULL_HANDLE;
    {  // (what this pass renders to is unreadable until an engine flush: flush_targets)
        auto& u = rc().unflushed;
        auto add = [&](Image* x) { if (x && !read_only(x) && std::find(u.begin(), u.end(), x) == u.end()) u.push_back(x); };
        for (int i = 0; i < 8; ++i) add(colors[i]);
        add(depth);
    }
    if (!secondaries) q_begin();
    if (st.frames == passlog_frame) {
        PassLog pl{};
        for (int i = 0; i < 5; ++i) pl.c[i] = colors[i] ? colors[i]->base + colors[i]->bind_slice : 0;
        pl.d = depth ? depth->base : 0;
        passlog.push_back(pl);
    }
    rc().pass_key = key, rc().pass_depth = depth, rc().pass_w = w, rc().pass_h = h;
}

// The engine's copy of a region of one render target into another (compute_copy, 0x7E05C0): a
// blit between the two targets' own images (the engine's copy shader converts between formats and
// does no filtering), recorded in order with the context's draws.
void Renderer::copy_target(const Draw& dr) {
    Image* src = color_target(dr.color[0], false);
    Image* dst = color_target(dr.color[1], true);
    if (!src || !dst || src == dst || src->depth || dst->depth) return;
    const uint32_t* r = dr.copy_rect;
    uint32_t sx = r[0], sy = r[1], w = r[2], h = r[3], dx = r[4], dy = r[5];
    if (uint64_t(dx) + w > dst->w || uint64_t(dy) + h > dst->h) dx = dy = 0;  // (callers with six arguments leave dx, dy unset)
    w = std::min({w, src->w - std::min(sx, src->w), dst->w - std::min(dx, dst->w)});
    h = std::min({h, src->h - std::min(sy, src->h), dst->h - std::min(dy, dst->h)});
    if (!w || !h) return;
    if (rc().in_pass) end_pass();
    barrier();
    const VkFormatFeatureFlags fs = format_props(src->format).optimalTilingFeatures, fd = format_props(dst->format).optimalTilingFeatures;
    if ((fs & VK_FORMAT_FEATURE_BLIT_SRC_BIT) && (fd & VK_FORMAT_FEATURE_BLIT_DST_BIT) &&
        is_int_format(src->format) == is_int_format(dst->format)) {
        VkImageBlit b{};
        b.srcSubresource = b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        b.srcOffsets[0] = {int32_t(sx), int32_t(sy), 0}, b.srcOffsets[1] = {int32_t(sx + w), int32_t(sy + h), 1};
        b.dstOffsets[0] = {int32_t(dx), int32_t(dy), 0}, b.dstOffsets[1] = {int32_t(dx + w), int32_t(dy + h), 1};
        vkCmdBlitImage(rc().cmd, src->image, VK_IMAGE_LAYOUT_GENERAL, dst->image, VK_IMAGE_LAYOUT_GENERAL, 1, &b, VK_FILTER_NEAREST);
    } else if (src->format == dst->format) {
        VkImageCopy c{};
        c.srcSubresource = c.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.srcOffset = {int32_t(sx), int32_t(sy), 0}, c.dstOffset = {int32_t(dx), int32_t(dy), 0}, c.extent = {w, h, 1};
        vkCmdCopyImage(rc().cmd, src->image, VK_IMAGE_LAYOUT_GENERAL, dst->image, VK_IMAGE_LAYOUT_GENERAL, 1, &c);
    } else {
        static int told = 0;
        if (told++ < 8) log("native renderer: target copy from format %d to %d not supported by the device", int(src->format), int(dst->format));
        return;
    }
    barrier();
    mark_target_write(dst, 3);
    ++target_copies;
    rc().snaps.clear(), rc().snap_key = 0;  // (the copy changes a target the pass may have snapshotted)
}

void Renderer::clear(const Draw& dr) {
    if (debug && st.frames >= debug_from && debug_lines < 600) {
        ++debug_lines;
        log("ng clear flags %#x color %g %g %g %g depth %g stencil %u | c0 %llx d %llx", dr.clear_flags,
            dr.clear_color[0], dr.clear_color[1], dr.clear_color[2], dr.clear_color[3], dr.clear_depth,
            dr.clear_stencil, (unsigned long long)dr.color[0][0] << 8, (unsigned long long)dr.depth[4] << 8);
    }
    static const std::vector<uint64_t> skip_ps = [] {  // D1_NG_SKIP_PS=<hex>,..: (testing) leave these out
        std::vector<uint64_t> v;
        if (const char* e = std::getenv("D1_NG_SKIP_PS"))
            for (const char* p = e; *p;) {
                char* end;
                v.push_back(std::strtoull(p, &end, 16));
                p = *end ? end + 1 : end;
            }
        return v;
    }();
    if (!skip_ps.empty() && std::find(skip_ps.begin(), skip_ps.end(), uint64_t(dr.ps)) != skip_ps.end()) return;
    Image* colors[8] = {};
    for (int i = 0; i < 5; ++i) colors[i] = color_target(dr.color[i]);
    Image* depth = depth_target(dr.depth);
    if (rc().in_pass && rc().pass_key == pass_key_of(colors, depth) && !rc().pass_live.empty()) end_pass();  // (it writes what the pass reads in place)
    begin_pass(colors, depth);
    VkClearAttachment att[6];
    uint32_t n = 0;
    for (uint32_t i = 0; i < 4; ++i)
        if ((dr.clear_flags >> (2 + i) & 1) && colors[i]) {
            att[n] = {VK_IMAGE_ASPECT_COLOR_BIT, i, {}};
            std::memcpy(att[n].clearValue.color.float32, dr.clear_color, 16);
            ++n;
        }
    VkImageAspectFlags da = 0;
    if ((dr.clear_flags & 0x40) && depth) da |= VK_IMAGE_ASPECT_DEPTH_BIT;
    const uint32_t stencil_wm = dr.stencil_ref >> 16 & 0xFF;
    const bool masked_stencil = (dr.clear_flags & 0x80) && depth && depth->stencil && stencil_wm != 0xFF;
    if ((dr.clear_flags & 0x80) && depth && depth->stencil && !masked_stencil) da |= VK_IMAGE_ASPECT_STENCIL_BIT;
    if (da) {
        att[n] = {da, 0, {}};
        att[n].clearValue.depthStencil = {dr.clear_depth, dr.clear_stencil};
        ++n;
    }
    if (!n && !masked_stencil) return;
    int32_t x = std::max(0, dr.vp[0]), y = std::max(0, dr.vp[1]);
    uint32_t w = dr.vp[2] > 0 ? uint32_t(dr.vp[2]) : rc().pass_w, h = dr.vp[3] > 0 ? uint32_t(dr.vp[3]) : rc().pass_h;
    w = std::min(w, rc().pass_w - std::min<uint32_t>(rc().pass_w, uint32_t(x)));
    h = std::min(h, rc().pass_h - std::min<uint32_t>(rc().pass_h, uint32_t(y)));
    if (!w || !h) return;
    for(unsigned i=0;i<4;++i)
        if(colors[i]&&(dr.clear_flags>>(2+i)&1)){
            mark_target_write(colors[i],3);
            rc().pass_written.push_back({colors[i],3});
        }
    const uint8_t aspects=uint8_t((da&VK_IMAGE_ASPECT_DEPTH_BIT?1:0)|
        ((da&VK_IMAGE_ASPECT_STENCIL_BIT)||(masked_stencil&&stencil_wm)?2:0));
    if(depth&&aspects){
        mark_target_write(depth,aspects);
        rc().pass_written.push_back({depth,aspects});
    }
    // An explicit clear changes the starting contents for following draws.
    rc().snaps.clear();rc().snap_key=0;
    if (st.frames == passlog_frame && !passlog.empty()) ++passlog.back().clears;
    VkClearRect r{{{x, y}, {w, h}}, 0, 1};
    if (n) vkCmdClearAttachments(rc().cmd, n, att, 1, &r);
    if (masked_stencil && stencil_wm) masked_stencil_clear(depth, dr.clear_stencil, stencil_wm, r.rect);
    ++st.clears;
}

// Inside the current pass: stencil = (stencil & ~write_mask) | (value & write_mask) over rect.
void Renderer::masked_stencil_clear(Image* depth, uint32_t value, uint32_t write_mask, const VkRect2D& rect) {
    static const uint32_t kVs[] = {
#include "fullscreen_vs.inc"
    };
    if (!fullscreen_vs) {
        VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        smi.codeSize = sizeof kVs;
        smi.pCode = kVs;
        vkCreateShaderModule(ctx.device, &smi, nullptr, &fullscreen_vs);
        VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        vkCreatePipelineLayout(ctx.device, &pli, nullptr, &empty_layout);
    }
    VkFormat cfmt[8]{};
    uint32_t ncolor = 0;
    for (uint32_t i = 0; i < 8; ++i)
        if (rc().pass_color[i]) cfmt[i] = rc().pass_color[i]->format, ncolor = i + 1;
    uint64_t key = depth->format;
    for (uint32_t i = 0; i < ncolor; ++i) key = mix(key, cfmt[i] + 1);
    VkPipeline& pipe = stencil_clear_pipes[key];
    if (!pipe) {
        VkPipelineShaderStageCreateInfo stage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        stage.stage = VK_SHADER_STAGE_VERTEX_BIT;
        stage.module = fullscreen_vs;
        stage.pName = "main";
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.stencilTestEnable = VK_TRUE;
        ds.front = {VK_STENCIL_OP_REPLACE, VK_STENCIL_OP_REPLACE, VK_STENCIL_OP_REPLACE, VK_COMPARE_OP_ALWAYS, 0xFF, 0xFF, 0};
        ds.back = ds.front;
        VkPipelineColorBlendAttachmentState cb[8]{};
        VkPipelineColorBlendStateCreateInfo cbs{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cbs.attachmentCount = ncolor;
        cbs.pAttachments = cb;
        const VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_STENCIL_REFERENCE,
                                      VK_DYNAMIC_STATE_STENCIL_WRITE_MASK};
        VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dy.dynamicStateCount = 4;
        dy.pDynamicStates = dyn;
        VkPipelineRenderingCreateInfo rci{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rci.colorAttachmentCount = ncolor;
        rci.pColorAttachmentFormats = cfmt;
        rci.depthAttachmentFormat = depth->format;
        rci.stencilAttachmentFormat = depth->format;
        VkGraphicsPipelineCreateInfo gci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rci};
        gci.stageCount = 1;
        gci.pStages = &stage;
        gci.pVertexInputState = &vi;
        gci.pInputAssemblyState = &ia;
        gci.pViewportState = &vp;
        gci.pRasterizationState = &rs;
        gci.pMultisampleState = &ms;
        gci.pDepthStencilState = &ds;
        gci.pColorBlendState = &cbs;
        gci.pDynamicState = &dy;
        gci.layout = pipe_layout;
        if (vkCreateGraphicsPipelines(ctx.device, pcache, 1, &gci, nullptr, &pipe) != VK_SUCCESS) pipe = VK_NULL_HANDLE;
    }
    if (!pipe) return;
    rc().dstate.valid = false;  // (its own pipeline and dynamic state)
    vkCmdBindPipeline(rc().cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    const VkViewport v{0, 0, float(rc().pass_w), float(rc().pass_h), 0, 1};
    vkCmdSetViewport(rc().cmd, 0, 1, &v);
    vkCmdSetScissor(rc().cmd, 0, 1, &rect);
    vkCmdSetStencilReference(rc().cmd, VK_STENCIL_FACE_FRONT_AND_BACK, value & 0xFF);
    vkCmdSetStencilWriteMask(rc().cmd, VK_STENCIL_FACE_FRONT_AND_BACK, write_mask);
    vkCmdDraw(rc().cmd, 3, 1, 0, 0);
}

// Pre-resolves every draw's textures and samplers to bindless IDs and 4-bit (TexDim, tex_kind)
// signatures before the draw loop runs. The run's owner holds m: cache entries,
// texture lifetime accounting and snapshot view creation are coherent. Workers
// consume only the resulting IDs, never the attachment or texture maps.
// Compare only bound slots: pooled Draw storage may contain unused words.
static bool same_tex_stage(const Draw& a,const Draw& b,unsigned stage,uint16_t mask){
    if(a.active_tex_mask[stage]!=mask||b.active_tex_mask[stage]!=mask)return false;
    for(uint32_t m=mask;m;m&=m-1){
        const auto i=__builtin_ctz(m);
        if(a.tex_res[stage][i]!=b.tex_res[stage][i]||
           std::memcmp(a.tex[stage][i],b.tex[stage][i],32)!=0)return false;
    }
    return true;
}
static bool same_sampler_stage(const Draw& a,const Draw& b,unsigned stage){
    const auto mask=a.smp_mask[stage];
    if(mask!=b.smp_mask[stage])return false;
    for(uint32_t m=mask;m;m&=m-1){
        const auto i=__builtin_ctz(m);
        if(std::memcmp(a.smp[stage][i],b.smp[stage][i],16)!=0)return false;
    }
    return true;
}
// Runs on the recording thread without the renderer lock for everything that does not need it:
// native texture views (their own table), the thread's caches and samplers (their own table). The
// lock is taken, and kept to the end, only when a draw samples a render target or a CPU-written
// texture (texture_view, target_for and the target tables are the renderer's).
// refused (with lk null): resolve only from what needs no lock; on the first lookup that would need it,
// stop and set *refused (the draw is then resolved again on the locked path).
void Renderer::resolve_draw_resources(Draw* const* draws, size_t count, std::unique_lock<std::mutex>* lk, bool* refused) {
    auto locked = [&](int why) -> bool {
        if (!lk && refused) return *refused = true, false;
        if (lk && !lk->owns_lock()) {
            ++lr_lock_why[why];
            const uint64_t t = now_ns();
            lk->lock();
            lr_wait_ns += now_ns() - t;
            ++lr_resolve_locked;
        }
        return true;
    };
    // target: resolved to a render target or a depth target's stencil, which only the target tables
    // (target_views_gen) decide; CPU-written textures also depend on the texture table (views_gen).
    // order: also depends on which target is current at the address (fallback, stencil): rebind_of.
    struct TvEntry { uint64_t key = 0, gen = 0, target_gen = 0; uint32_t rebind_gen = 0; ViewHandle vh{}; Image* tex = nullptr; uint64_t res=0; uint32_t words[8]{}; bool target=false, order=false; };
    static thread_local std::unique_ptr<TvEntry[]> tvc_ptr;
    if (!tvc_ptr) tvc_ptr = std::make_unique<TvEntry[]>(4096);
    TvEntry* const tvc = tvc_ptr.get();
    struct SmpPair { uint64_t key = 0; uint16_t lin = 0, near = 0; uint32_t words[4]{}; };
    static thread_local std::unique_ptr<SmpPair[]> smc_ptr;
    if (!smc_ptr) smc_ptr = std::make_unique<SmpPair[]>(1024);
    SmpPair* const smc = smc_ptr.get();

    const uint64_t gen = views_gen.load(std::memory_order_acquire);
    const uint64_t tg = target_views_gen.load(std::memory_order_acquire);
    const uint64_t sub_no = rc().submit_no;
    const Draw* prior=nullptr;
    for (size_t di = 0; di < count; ++di) {
        Draw& dr = *draws[di];
        if (dr.kind != Draw::Indexed && dr.kind != Draw::Auto) continue;
        // The shader identity and sampled-slot set were selected in
        // pre_pass. Keep the same selection for feedback and resolution.
        if (!dr.vb_sig) {
            uint64_t vsig = 0;
            for (uint32_t i = 0; i < 16; ++i)
                vsig = mix(vsig, uint64_t(dr.vb[i].stride) | uint64_t(dr.vb[i].dfmt | dr.vb[i].nfmt << 4) << 32);
            dr.vb_sig = vsig | 1;
        }
        for (int s = 0; s < 2; ++s) {
            uint64_t tsig = 0;
            uint16_t fmask = 0;
            // Already-resolved native stages have no dynamic target dependencies.
            if(prior&&dr.native_tex_ready[s]==dr.active_tex_mask[s]&&
               prior->native_tex_ready[s]==dr.native_tex_ready[s]&&
               std::memcmp(prior->tex_dk[s],dr.tex_dk[s],sizeof dr.tex_dk[s])==0){
                tsig=prior->tex_sig[s];fmask=dr.tex_filter_mask[s];
            }else for (uint32_t msk = dr.active_tex_mask[s]; msk; msk &= msk - 1) {
                const uint32_t slot = __builtin_ctz(msk);
                const uint16_t bit=uint16_t(1u<<slot);
                if(dr.native_tex_ready[s]&bit){
                    tsig|=uint64_t(dr.tex_dk[s][slot]&0xf)<<(slot*4);
                    fmask|=dr.tex_filter_mask[s]&bit;
                    continue;
                }
                const uint32_t* T = dr.tex[s][slot];
                const gcn::TexDim dim = slot_dim(T);
                const uint64_t tres = dr.tex_res[s][slot];
                if (ViewHandle nv; native_texture_view(dr.tex_obj[s][slot], tres, T, dim, nv)) {
                    const uint8_t dk = uint8_t((nv.dim & 3) | ((nv.kind & 3) << 2));
                    dr.tex_view[s][slot] = nv.id;
                    dr.tex_dk[s][slot] = dk;
                    if (nv.filterable) fmask |= bit;
                    tsig |= uint64_t(dk & 0xF) << (slot * 4);
                    continue;
                }
                if (tres) {  // an engine texture the native table does not own: never drawn from guest memory
                    const uint8_t kind = fmt::decode_tsharp(T).nfmt == 4 ? 1u : fmt::decode_tsharp(T).nfmt == 5 ? 2u : 0u;
                    const ViewHandle nv{dummy_views[int(dim) * 3 + kind], 0, uint8_t(dim), kind, kind == 0};
                    const uint8_t dk = uint8_t((nv.dim & 3) | ((nv.kind & 3) << 2));
                    dr.tex_view[s][slot] = nv.id;
                    dr.tex_dk[s][slot] = dk;
                    if (nv.filterable) fmask |= bit;
                    tsig |= uint64_t(dk & 0xF) << (slot * 4);
                    ++ntex_unowned_draws;
                    continue;
                }
                const uintptr_t rt = dr.tex_target[s][slot];
                if (rt && s == 1 && !rc().local_reads.empty()) {  // (the attachment, read in place: no view)
                    const auto lr = std::find_if(rc().local_reads.begin(), rc().local_reads.end(),
                                                 [&](const Recorder::LocalRead& x) { return x.dr == &dr && x.slot == slot; });
                    if (lr != rc().local_reads.end()) {
                        const uint8_t dk = uint8_t((lr->j & 3) | (3u << 2));
                        dr.tex_view[s][slot] = 0;
                        dr.tex_dk[s][slot] = dk;
                        tsig |= uint64_t(dk & 0xF) << (slot * 4);
                        continue;
                    }
                }
                const uint64_t key = (hash_bytes(T, 32) ^ tres * 0xC2B2AE3D27D4EB4Full ^ uint64_t(rt) * 0xD6E8FEB86659FD93ull) ^
                                     (uint64_t(dim) + 1) * 0x9E3779B97F4A7C15ull;
                TvEntry& e = tvc[key & 4095];
                ViewHandle vh;
                const uint64_t dependency = tres ? 0 : tg;
                if (rt) {
                    ++rec_samples;
                    if (e.key == key && e.target_gen == dependency && e.vh.id && std::memcmp(e.words, T, 32) == 0) vh = e.vh;
                    else {
                        if (!locked(1)) return;
                        vh = record_view(reinterpret_cast<Image*>(rt & ~uintptr_t(2)), rt & 2, T);
                        e = {key, gen, dependency, 0, vh, nullptr, tres, {}, true, false};
                        std::memcpy(e.words, T, 32);
                    }
                } else if (e.key == key && (e.target || e.gen == gen) && e.target_gen == dependency &&
                    e.vh.id &&
                    e.res==tres&&std::memcmp(e.words,T,32)==0 && !(e.tex && e.tex->stale.load(std::memory_order_relaxed))) {
                    vh = e.vh;
                    if (e.tex) touch_image(e.tex, sub_no, __atomic_load_n(&st.frames, __ATOMIC_RELAXED));
                } else {
                    if (!locked(1)) return;
                    vh = texture_view(T, dim);
                    e = {key, gen, dependency, 0, vh, tv_texture, tres, {}, false, false};
                    std::memcpy(e.words,T,32);
                    if (!tv_texture) e.key = ~key;  // (a placeholder is never reused: the next draw tries again)
                }
                // Snapshots are pass-local, not part of the persistent cache.
                // Resolve by the actual target object, including stencil/read aliases.
                if (!tres && !rc().snaps.empty()) {
                    if (rt) {
                        Image* att = reinterpret_cast<Image*>(rt & ~uintptr_t(2));
                        const bool stencil = rt & 2;
                        for (auto& [source, snap] : rc().snaps)
                            if (source == att) {
                                if (!locked(2)) return;
                                vh = stencil ? view(snap, VK_IMAGE_VIEW_TYPE_2D, {}, 0, true, true) : target_view(snap, source, T);
                                break;
                            }
                        goto snap_done;
                    }
                    // (this list's own snapshot views, keyed by the T# and the snapshot set: the
                    // lock only for the first run that samples it)
                    uint64_t sk = hash_bytes(T, 32);
                    for (auto& [a, b] : rc().snaps) sk = mix(mix(sk, uint64_t(a)), uint64_t(b));
                    bool found = false;
                    for (auto& [k2, v2] : rc().snap_views)
                        if (k2 == sk) { if (v2.id) vh = v2; found = true; break; }
                    if (found) goto snap_done;
                    if (!locked(2)) return;
                    // (not a render target: no attachment of the pass to stand in for)
                    const bool stencil = false;
                    Image* att = nullptr;
                    ViewHandle snapped{};
                    for (auto& [source, snap] : rc().snaps) {
                        if (source != att) continue;
                        vh = snapped = stencil ? view(snap, VK_IMAGE_VIEW_TYPE_2D, {}, 0, true, true)
                                               : target_view(snap, source, T);
                        break;
                    }
                    rc().snap_views.push_back({sk, snapped});
                }
                snap_done:
                dr.tex_view[s][slot] = vh.id;
                const uint8_t dk = uint8_t((vh.dim & 3) | ((vh.kind & 3) << 2));
                dr.tex_dk[s][slot] = dk;
                if (vh.filterable) fmask |= uint16_t(1u << slot);
                tsig |= uint64_t(dk & 0xF) << (slot * 4);
            }
            dr.tex_filter_mask[s] = fmask;
            dr.tex_sig[s] = tsig;

            if(prior&&same_sampler_stage(dr,*prior,s)){
                std::memcpy(dr.smp_lin[s],prior->smp_lin[s],sizeof dr.smp_lin[s]);
                std::memcpy(dr.smp_near[s],prior->smp_near[s],sizeof dr.smp_near[s]);
            }else for (uint32_t msk = dr.smp_mask[s]; msk; msk &= msk - 1) {
                const uint32_t slot = __builtin_ctz(msk);
                const uint32_t* S = dr.smp[s][slot];
                const uint64_t key = hash_bytes(S, 16) | 1;
                SmpPair& se = smc[key & 1023];
                if (se.key != key || !se.lin || !se.near||std::memcmp(se.words,S,16)!=0) {
                    const uint16_t lin = sampler_id(S, false);
                    const uint16_t near = sampler_id(S, true);
                    se = {key, lin, near,{}};
                    std::memcpy(se.words,S,16);
                }
                dr.smp_lin[s][slot] = se.lin;
                dr.smp_near[s][slot] = se.near;
            }
        }
        prior=&dr;
    }
}

// One draw into a recording context: references only finished GPU objects (pipelines, bindless
// texture/sampler IDs, geometry cache buffers, and ring buffer offsets) with state-diffed
// command emission and no global renderer lock on the draw path.
void Renderer::draw(const Draw& dr, Rec& r, Image* const* run_colors, Image* run_depth,
                    Draw* const* followers,size_t available,size_t* consumed) {
    auto skip = [&](const char* why) {
        std::unique_lock<std::mutex> lk(skip_m, std::defer_lock);
        if (r.parallel) lk.lock();
        this->skip(why);
    };
    VkCommandBuffer cmd = r.cmd;
    uint64_t t0 = now_ns();
    auto lap = [&](uint64_t& acc) {
        const uint64_t t = now_ns();
        acc += t - t0;
        t0 = t;
    };
    if (!dr.vs || uint64_t(dr.vs) < 0x10000 || (dr.ps && uint64_t(dr.ps) < 0x10000)) {
        return skip("no shader");
    }
    // All callers prepare a fixed native attachment set before recording.
    // Never reconstruct or copy console attachment state in the draw loop.
    Image* const* colors=run_colors;
    Image* depth=run_depth;
    if(!r.target_signature_valid){
        if(!colors||(!depth&&std::none_of(colors,colors+8,[](Image* x){return x!=nullptr;})))return skip("no target");
        r.target_color_signature=color_format_signature(colors);
        r.target_depth_signature=depth_format_signature(depth);
        r.target_signature_valid=true;
    }

    // 1. Pipeline lookup via lock-free thread-local memo table (invariant across target changes)
    Pipeline* p = nullptr;
    const auto mask_epoch=shader_mask_epoch.load(std::memory_order_acquire);
    const Rec::PipeIdent* prev=r.last_pipeline_draw?&r.last_ident:nullptr;
    // Rec is scoped to one fixed-attachment run. Identical adjacent PSO
    // state needs neither a hash nor a thread-local/global pipeline lookup.
    if(run_colors&&prev&&r.last_pipeline&&r.last_pipeline_mask_epoch==mask_epoch&&
       prev->vs==(const void*)dr.vs&&prev->ps==(const void*)dr.ps&&
       prev->shader_res[0]==dr.shader_res[0]&&prev->shader_res[1]==dr.shader_res[1]&&
       prev->state==dr.state&&prev->vb_sig==dr.vb_sig&&
       prev->tex_sig[0]==dr.tex_sig[0]&&prev->tex_sig[1]==dr.tex_sig[1]){
        p=r.last_pipeline;++r.memo_tl;
    }else{
        struct TlMemo { uint64_t key = 0; Pipeline* p = nullptr; };
        static thread_local std::unique_ptr<TlMemo[]> tlm_ptr;
        if (!tlm_ptr) tlm_ptr = std::make_unique<TlMemo[]>(8192);
        TlMemo* const tlm = tlm_ptr.get();
        const uint64_t k = pipe_key(dr,r.target_color_signature,r.target_depth_signature);
        TlMemo& e = tlm[k & 8191];
        if (e.key == k && e.p) {
            p = e.p;
            ++r.memo_tl;
        } else {
            p = draw_pipeline(dr, colors, depth, k);
            if (p) e = {k, p};
        }
    }
    if (!p || !pipeline_now(p)) return skip("pipeline");  // (failed to build)
    r.last_ident={(const void*)dr.vs,(const void*)dr.ps,{dr.shader_res[0],dr.shader_res[1]},dr.vb_sig,{dr.tex_sig[0],dr.tex_sig[1]},dr.state};
    r.last_pipeline_draw=true;r.last_pipeline=p;
    // If translation published a mask, force normal lookup on the next draw.
    r.last_pipeline_mask_epoch=mask_epoch;
    lap(r.t_pipe);

    // 2. Geometry: native allocations were selected in the ordered
    // preparation pass. Only genuinely dynamic data needs upload here.

    VkBuffer vbufs[16];
    VkDeviceSize voffs[16], vsizes[16];
    uint32_t vmask = 0,whole_vmask=0;
    // Auto draws read vertices [first_vertex, first_vertex + count): a stream copied from memory
    // that is no engine resource is copied from vertex 0 so first_vertex addresses it unchanged.
    uint32_t vfirst = 0, vlast = dr.count ? dr.first_vertex + dr.count - 1 : 0;
    bool ige = false, ige_whole = false;
    uint32_t first_index = 0;
    VkBuffer ige_buf = VK_NULL_HANDLE;
    uint64_t ige_off = 0;
    const uint32_t istride = dr.index32 ? 4u : 2u;
    // CPU index inspection (quad expansion or mixed dynamic vertices)
    // requires an owned exact-version slice, never an unchecked pointer.
    static thread_local std::vector<uint8_t> index_scratch;
    const uint8_t* index_data=nullptr;
    auto indices=[&]()->const uint8_t*{
        if(index_data)return index_data;
        const uint64_t bytes=uint64_t(dr.count)*istride;
        if(!bytes||bytes>(64ull<<20))return nullptr;
        index_scratch.resize(size_t(bytes));
        if(!read_geometry_range(dr.ires,dr.index_addr,bytes,index_scratch.data()))return nullptr;
        return index_data=index_scratch.data();
    };

    if (dr.kind == Draw::Indexed && dr.index_addr >= 0x10000 && dr.count && dr.prim != 0x13) {
        const uint64_t ibytes = uint64_t(dr.count) * istride;
        const bool ires = dr.ires.id && dr.index_addr >= dr.ires.base &&
                          dr.index_addr + ibytes <= dr.ires.base + dr.ires.size &&
                          ((dr.index_addr - dr.ires.base) % istride == 0);
        if (dr.ires.id && !ires) __atomic_fetch_add(&st.why_ib_range, 1, __ATOMIC_RELAXED);
        if(ires&&(dr.native_geo_mask&(1u<<16))){
            ige=ige_whole=true;
            ige_buf=(VkBuffer)dr.native_geo[16].buffer;
            ige_off=dr.native_geo[16].offset;
            first_index=uint32_t((dr.index_addr-dr.ires.base)/istride);
            ++r.native_geometry_bindings;
        }else if(!dr.ires.id){
            // Indices come from engine index buffers (resources and the ones the engine creates,
            // index_buffer_create); draw_quads draws no index buffer. Index memory that is no engine
            // resource has no native owner: a BLOCKER (none in the character screen, orbit or Earth patrol).
            if (__atomic_fetch_add(&st.geo_unowned, 1, __ATOMIC_RELAXED) < 8)
                log("native renderer: BLOCKER: indices at %#llx are in memory that is no engine resource (caller %#llx)",
                    (unsigned long long)dr.index_addr, (unsigned long long)dr.caller);
            return skip("indices in memory that is no engine resource");
        }
    }

    // Check if any vertex stream used by this draw lacks an engine resource buffer and needs [vfirst, vlast]
    bool need_vrange = !ige && dr.kind == Draw::Indexed && dr.index_addr >= 0x10000 && dr.count;
    if (!need_vrange && ige_whole) {
        for(uint32_t m=p->range_slots;m;m&=m-1){
            const uint32_t slot=__builtin_ctz(m);
            const uint64_t base = dr.vb[slot].address;
            const uint32_t stride = dr.vb[slot].stride;
            const Draw::Res& R = dr.vres[slot];
            if (!stride) continue;
            if (!(R.id && dr.inline_vertices.empty() && base >= R.base && base < R.base + R.size)) {
                need_vrange = true;
                break;
            }
        }
    }
    if (need_vrange && dr.kind == Draw::Indexed && dr.index_addr >= 0x10000 && dr.count) {
        const auto* data=indices();
        if(!data)return skip("unavailable index source epoch");
        vfirst=UINT32_MAX,vlast=0;
        if(dr.index32){
            const uint32_t* ix=reinterpret_cast<const uint32_t*>(data);
            for (uint32_t i = 0; i < dr.count; ++i)
                if (ix[i] != 0xFFFFFFFFu) vfirst = std::min(vfirst, ix[i]), vlast = std::max(vlast, ix[i]);
        } else {
            const uint16_t* ix=reinterpret_cast<const uint16_t*>(data);
            for (uint32_t i = 0; i < dr.count; ++i)
                if (ix[i] != 0xFFFF) vfirst = std::min<uint32_t>(vfirst, ix[i]), vlast = std::max<uint32_t>(vlast, ix[i]);
        }
        if (vfirst > vlast) vfirst = vlast = 0;
    }

    for(uint32_t m=p->vertex_slots;m;m&=m-1){
        const uint32_t slot=__builtin_ctz(m);
        const uint64_t base = dr.vb[slot].address;
        const uint32_t stride = dr.vb[slot].stride;
        const uint32_t records = std::max(dr.vb[slot].records, 1u);
        const bool per_instance = (p->instance_slots>>slot&1)!=0;
        const Draw::Res& R = dr.vres[slot];

        // Fast path: engine vertex buffer resource bound from base (vfirst = 0 when ige_whole or auto draw)
        if (R.id && dr.inline_vertices.empty() && stride && base >= R.base && base < R.base + R.size) {
            const uint32_t voff_idx = (!per_instance && !ige_whole) ? vfirst : 0;
            const uint64_t src = base + uint64_t(voff_idx) * stride;
            if (src < R.base + R.size) {
                VkBuffer gbuf=VK_NULL_HANDLE;
                uint64_t goff=0;
                if(dr.native_geo_mask&(1u<<slot)){
                    gbuf=(VkBuffer)dr.native_geo[slot].buffer;
                    goff=dr.native_geo[slot].offset;
                    ++r.native_geometry_bindings;
                }
                if (gbuf) {
                    const uint64_t rel = src - R.base;
                    vbufs[slot] = gbuf;
                    voffs[slot] = goff + rel;
                    vsizes[slot] = std::min<uint64_t>(uint64_t(records - std::min(voff_idx, records - 1)) * stride, R.size - rel);
                    vmask |= 1u << slot;
                    if(voff_idx==0)whole_vmask|=1u<<slot;
                    continue;
                }
            }
        }

        // Dynamic / uncached vertex stream: when ige_whole was set, vfirst is shifted inside the buffer so vertexOffset stays 0
        const uint32_t lo = per_instance ? 0 : (ige_whole ? 0 : vfirst);
        const uint32_t hi = per_instance ? std::max(dr.instances, 1u) - 1 : vlast;
        const uint32_t first = stride ? lo : 0, last = stride ? std::min(hi, records - 1) : 0;
        if (first >= records && stride) {
            const uint64_t off = rec_ring(r, 16);
            if (off == UINT64_MAX) return skip("ring full");
            std::memset(ring.map + off, 0, 16);
            vbufs[slot] = ring.buf, voffs[slot] = off, vsizes[slot] = 16;
            vmask |= 1u << slot;
            continue;
        }
        uint64_t size = stride ? uint64_t(last - first + 1) * stride : 16;
        uint64_t src = base + uint64_t(first) * stride;
        if (!dr.inline_vertices.empty()) {
            if (src >= dr.inline_vertices.size()) return skip("inline vertex offset");
            size = std::min<uint64_t>(size, dr.inline_vertices.size() - src);
            src += uint64_t(dr.inline_vertices.data());
        } else if (!R.id) {
            // Vertices come from engine vertex buffers (resources and the ones the engine creates) or the
            // draw's own inline data. A stream in memory that is no engine resource has no native
            // owner: a BLOCKER (none in the character screen, orbit or Earth patrol). A null stream
            // reads zeros, as the console's does.
            if (base >= 0x10000) {
                if (__atomic_fetch_add(&st.geo_unowned, 1, __ATOMIC_RELAXED) < 8)
                    log("native renderer: BLOCKER: vertex stream %u at %#llx is in memory that is no engine resource (caller %#llx)",
                        slot, (unsigned long long)base, (unsigned long long)dr.caller);
                return skip("vertices in memory that is no engine resource");
            }
            const uint64_t zsz = std::max<uint64_t>(stride ? stride : 16, 16);
            const uint64_t off = rec_ring(r, zsz, 16);
            if (off == UINT64_MAX) return skip("ring full");
            std::memset(ring.map + off, 0, zsz);
            vbufs[slot] = ring.buf, voffs[slot] = off, vsizes[slot] = zsz;
            vmask |= 1u << slot;
            continue;
        }
        size = std::min<uint64_t>(size, 64ull << 20);
        const uint64_t off = rec_ring(r, std::max<uint64_t>(size, 16), 256);
        if (off == UINT64_MAX) return skip("ring full");
        if(dr.inline_vertices.empty()&&R.id){
            // Capacity pressure may require a native upload-ring copy. It
            // must still consume exactly the captured resource version.
            if(!read_geometry_range(R,src,size,ring.map+off))
                return skip("unavailable vertex source epoch");
        }else std::memcpy(ring.map+off,reinterpret_cast<const void*>(src),size);
        r.bytes_vtx += size;
        if (size < 16) std::memset(ring.map + off + size, 0, 16 - size);
        vbufs[slot] = ring.buf, voffs[slot] = off, vsizes[slot] = std::max<uint64_t>(size, 16);
        vmask |= 1u << slot;
    }
    lap(r.t_geo);

    // 3. The stages' resources. Constant buffers: uniform buffers pushed with the draw (set 1), each the
    // range the draw binds of the game's own constant memory, read in place. Textures and samplers: their
    // bindless indices, in the push constants. Only what changed since the previous draw of the command
    // buffer is set again.
    DrawState& ds = *r.ds;
    bool push_dirty = !ds.valid;
    VkDescriptorBufferInfo cb_info[32];
    VkWriteDescriptorSet cb_write[32];
    uint32_t n_cb = 0;
    // A skipped draw must not leave the state marked as bound in the command buffer.
    struct StageCommit {
        DrawState& state;
        bool committed=false;
        ~StageCommit(){
            if(!committed){
                state.valid=false;
                state.stage_valid[0]=state.stage_valid[1]=false;
            }
        }
    } stage_commit{ds};
    const uint64_t cb_align = cb_alignment();
    for (int s = 0; s < 2; ++s) {
        const Shader* sh = s ? p->ps : p->vs;
        if (!sh) continue;
        const uint32_t cb_m = sh->res.cb_mask;
        const uint32_t tex_m = sh->res.tex_mask;
        const uint32_t smp_m = sh->res.samp_mask;
        if (!(cb_m | tex_m | smp_m)) continue;
        if (!ds.stage_valid[s]) ds.cb_valid_mask[s] = 0;
        ds.stage_valid[s] = true;
        for (uint32_t m = cb_m; m; m &= m - 1) {
            const uint32_t slot = __builtin_ctz(m);
            const auto& c = dr.cb[s][slot];
            if ((ds.cb_valid_mask[s]&(1u<<slot)) && ds.cb_bound[s][slot].addr == c.addr && ds.cb_bound[s][slot].size == c.size)
                continue;
            const uint32_t size = std::min<uint32_t>(std::max(16u, (c.size + 15) & ~15u), gcn::kConstBufferBytes);
            VkDescriptorBufferInfo& bi = cb_info[n_cb];
            if (c.addr >= 0x10000) {
                if (c.addr < cmem_base || c.addr - cmem_base + size > cmem_size) {
                    if (cmem_outside++ < 8)
                        log("native renderer: constant buffer %#llx (%u bytes) is outside the game's constant memory",
                            (unsigned long long)c.addr, c.size);
                    return skip("constants outside constant memory");
                }
                // the range itself; the engine allocates constants in kConstChunk chunks, and nothing it bound
                // lies past its chunk. Its allocations are aligned for uniform buffers (ctx_alloc).
                const uint64_t src = c.addr - cmem_base, chunk_end = (src | (kConstChunk - 1)) + 1;
                const uint64_t bytes = std::min<uint64_t>(size, chunk_end - src);
                if (src & (cb_align - 1)) {
                    if (cmem_misaligned++ < 8)
                        log("native renderer: BLOCKER: constant buffer %#llx is bound off the GPU's uniform-buffer alignment (%llu)",
                            (unsigned long long)c.addr, (unsigned long long)cb_align);
                    return skip("constants off the uniform-buffer alignment");
                }
                bi = {cmem_buf, src, bytes};
                r.bytes_cb += bytes;
                ++cb_align_n[(c.addr & 255) == 0 ? 0 : (c.addr & 63) == 0 ? 1 : (c.addr & 15) == 0 ? 2 : 3];
            } else {
                bi = {cb_zero.buf, 0, size};  // (no buffer bound: zeros)
            }
            VkWriteDescriptorSet& w = cb_write[n_cb++];
            w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w.dstBinding = uint32_t(s) * 16 + slot, w.descriptorCount = 1;
            w.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, w.pBufferInfo = &bi;
            ds.cb_bound[s][slot] = c;
            ds.cb_valid_mask[s] |= uint16_t(1u << slot);
        }
        // texture and sampler indices: (view & 0xFFFF) | (sampler << 16)
        for (uint32_t m = tex_m | smp_m; m; m &= m - 1) {
            const uint32_t slot = __builtin_ctz(m);
            uint32_t word = ds.slot_words[s * 16 + slot];
            if (tex_m >> slot & 1) word = (word & 0xFFFF0000u) | dr.tex_view[s][slot];
            if (smp_m >> slot & 1) {
                const uint16_t used_tex = uint16_t(sh->res.sampler_textures[slot]) & dr.tex_mask[s];
                const bool nearest = (used_tex & ~dr.tex_filter_mask[s]) != 0;
                const uint16_t sid = nearest ? dr.smp_near[s][slot] : dr.smp_lin[s][slot];
                word = (word & 0xFFFFu) | (uint32_t(sid) << 16);
            }
            if (word != ds.slot_words[s * 16 + slot]) ds.slot_words[s * 16 + slot] = word, push_dirty = true;
        }
    }
    lap(r.t_desc);

    // 4. Indices
    uint32_t count = dr.count;
    uint64_t ioff = 0;
    VkBuffer index_buf = ring.buf;
    bool indexed = dr.kind == Draw::Indexed;
    VkIndexType itype = dr.index32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
    int32_t vertex_offset = 0;
    if (dr.prim == 0x13 && indexed && dr.index_addr < 0x10000) return skip("null index buffer");
    if (dr.prim == 0x13) {  // quad list -> two triangles per quad
        const uint32_t quads = count / 4;
        const uint64_t o = rec_ring(r, uint64_t(quads) * 6 * 4, 4);
        if (o == UINT64_MAX) return skip("ring full");
        uint32_t* out = reinterpret_cast<uint32_t*>(ring.map + o);
        const uint8_t* source=indexed?indices():nullptr;
        if(indexed&&!source)return skip("unavailable quad index source epoch");
        for (uint32_t q = 0; q < quads; ++q) {
            uint32_t v[4];
            for (int k = 0; k < 4; ++k) {
                const uint32_t i = q * 4 + k;
                v[k] = !indexed ? dr.first_vertex + i
                     : dr.index32 ? reinterpret_cast<const uint32_t*>(source)[i]
                                  : reinterpret_cast<const uint16_t*>(source)[i];
            }
            const uint32_t t[6] = {v[0], v[1], v[2], v[0], v[2], v[3]};
            std::memcpy(out + q * 6, t, sizeof t);
        }
        ioff = o, count = quads * 6, indexed = true, itype = VK_INDEX_TYPE_UINT32;
        first_index = 0;
        vertex_offset = ige_whole ? 0 : -int32_t(vfirst);
    } else if (indexed && ige) {
        index_buf = ige_buf, ioff = ige_off;
        vertex_offset = ige_whole ? 0 : -int32_t(vfirst);
    } else if (indexed) {
        if (dr.index_addr < 0x10000) return skip("null index buffer");
        const uint64_t ibytes = uint64_t(count) * istride;
        const auto* source=indices();
        if(!source)return skip("unavailable index source epoch");
        ioff=rec_copy(r,source,ibytes);
        r.bytes_idx += ibytes;
        if (ioff == UINT64_MAX) return skip("ring full");
        first_index = 0;
        vertex_offset = ige_whole ? 0 : -int32_t(vfirst);
    }
    if (!count) return;
    lap(r.t_idx);

    if(!r.parallel&&(!r.fixed_inline_pass||!r.inline_pass_started||!rc().in_pass)){
        begin_pass(colors,depth);
        r.inline_pass_started=true;
    }
    lap(r.t_pbeg);
    if (!r.parallel && st.frames == passlog_frame && !passlog.empty()) {
        auto& pl = passlog.back();
        if (!pl.draws++) {
            pl.first_vs = uint64_t(dr.vs), pl.first_ps = uint64_t(dr.ps), pl.caller = dr.caller;
        }
    }

    // 5. State-diffed command emission
    if (const VkPipeline pp = p->pipeline.load(std::memory_order_acquire); !ds.valid || ds.pipe != pp)
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pp), ds.pipe = pp;
    if (push_dirty)
        vkCmdPushConstants(cmd, pipe_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, gcn::kSlotWordsBytes, ds.slot_words);
    if (n_cb) vkCmdPushDescriptorSet(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_layout, gcn::kConstBufferSet, n_cb, cb_write);
    {  // a local read: the pass's colour attachments as input attachments, and the earlier draws' writes made
       // visible to this draw's reads of its own pixel (a framebuffer-local dependency inside the pass)
        bool local = false;
        for (uint32_t m = dr.active_tex_mask[1]; m && !local; m &= m - 1) local = (dr.tex_dk[1][__builtin_ctz(m)] >> 2 & 3) == 3;
        if (local) {
            // (a list's own primary command buffer: Rec::parallel only says it records on the engine's
            // thread, beside others; a pass whose contents are secondaries cannot hold the barrier)
            if (r.secondary || rc().pass_secondary) return skip("a local read in a pass of secondary command buffers");
            const VkDescriptorSet set = input_attachment_set(colors);
            if (!set) return skip("no input-attachment descriptor set");
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_layout, gcn::kInputAttachmentSet, 1, &set, 0, nullptr);
            VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, nullptr, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                VK_ACCESS_2_INPUT_ATTACHMENT_READ_BIT};
            VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            di.dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
            di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
            vkCmdPipelineBarrier2(cmd, &di);
            ++r.local_reads;
        }
    }
    stage_commit.committed=true;
    if (!ds.valid) ds.vmask = 0;
    // Only visit used bindings. Most meshes consume far fewer than 16
    // streams; never read the uninitialized entries in vbufs/voffs/vsizes.
    uint32_t changed=vmask&~ds.vmask;
    for(uint32_t m=vmask&ds.vmask;m;m&=m-1){
        const uint32_t k=__builtin_ctz(m);
        if(ds.vb[k]!=vbufs[k]||ds.voff[k]!=voffs[k]||ds.vsize[k]!=vsizes[k])changed|=1u<<k;
    }
    while(changed){
        const uint32_t slot=__builtin_ctz(changed);
        uint32_t end=slot+1;
        while(end<16&&(changed&(1u<<end)))++end;
        vkCmdBindVertexBuffers2(cmd,slot,end-slot,&vbufs[slot],&voffs[slot],&vsizes[slot],nullptr);
        if(lt_on)for(uint32_t k=slot;k<end;++k)lt_ref(vbufs[k],voffs[k]);
        for(uint32_t k=slot;k<end;++k){
            ds.vb[k]=vbufs[k];ds.voff[k]=voffs[k];ds.vsize[k]=vsizes[k];
        }
        const uint32_t bound=((1u<<end)-1)&~((1u<<slot)-1);
        ds.vmask|=bound;changed&=~bound;
    }
    lap(r.t_vbind);

    // Viewport/scissor arithmetic depends on raw engine state and pass
    // extent only. Avoid recomputing floats and comparing Vulkan structs
    // for every draw of the same camera.
    if(!ds.valid||ds.raw_pass_w!=rc().pass_w||ds.raw_pass_h!=rc().pass_h||
       std::memcmp(ds.raw_vp,dr.vp,sizeof dr.vp)!=0||
       ds.raw_znear!=dr.znear||ds.raw_zfar!=dr.zfar||ds.raw_zk!=dr.zk){
    VkViewport vp{};
    vp.x = float(dr.vp[0]), vp.width = float(dr.vp[2] > 0 ? dr.vp[2] : int32_t(rc().pass_w));
    vp.y = float(dr.vp[1] + (dr.vp[3] > 0 ? dr.vp[3] : int32_t(rc().pass_h)));
    vp.height = -float(dr.vp[3] > 0 ? dr.vp[3] : int32_t(rc().pass_h));
    const float range = dr.zfar - dr.znear;
    float zmin = range != 0 ? dr.znear / range : 0.0f, zmax = range != 0 ? zmin + dr.zk / range : 1.0f;
    vp.minDepth = std::clamp(zmin, 0.0f, 1.0f), vp.maxDepth = std::clamp(zmax, 0.0f, 1.0f);
    if (!ds.valid || std::memcmp(&ds.vp, &vp, sizeof vp) != 0) vkCmdSetViewport(cmd, 0, 1, &vp), ds.vp = vp;
    const int32_t sx = std::max(0, dr.vp[0]), sy = std::max(0, dr.vp[1]);
    VkRect2D sc{{sx, sy},
                {std::min<uint32_t>(rc().pass_w - std::min<uint32_t>(rc().pass_w, sx), uint32_t(std::max(1.0f, vp.width))),
                 std::min<uint32_t>(rc().pass_h - std::min<uint32_t>(rc().pass_h, sy), uint32_t(std::max(1.0f, -vp.height)))}};
    if (!ds.valid || std::memcmp(&ds.sc, &sc, sizeof sc) != 0) vkCmdSetScissor(cmd, 0, 1, &sc), ds.sc = sc;
    std::memcpy(ds.raw_vp,dr.vp,sizeof dr.vp);
    ds.raw_pass_w=rc().pass_w;ds.raw_pass_h=rc().pass_h;
    ds.raw_znear=dr.znear;ds.raw_zfar=dr.zfar;ds.raw_zk=dr.zk;
    }
    if (const uint64_t dkey = uint64_t(dr.state) << 2 | (depth ? 1 : 0) | (depth && depth->stencil ? 2 : 0);
        !ds.valid || ds.dyn_key != dkey) {
        // the render state that pipelines leave dynamic (VK_EXT_graphics_pipeline_library parts)
        const RenderState& rsd = render_state_of(dr.state);
        vkCmdSetCullMode(cmd, opt.no_cull ? VK_CULL_MODE_NONE : VkCullModeFlags(rsd.cull));
        vkCmdSetFrontFace(cmd, VkFrontFace(rsd.front_face));
        vkCmdSetDepthBiasEnable(cmd, rsd.depth_bias);
        vkCmdSetDepthTestEnable(cmd, depth && rsd.depth_test);
        vkCmdSetDepthWriteEnable(cmd, depth && rsd.depth_write);
        vkCmdSetDepthCompareOp(cmd, VkCompareOp(rsd.depth_compare));
        vkCmdSetStencilTestEnable(cmd, depth && depth->stencil && rsd.stencil_test);
        vkCmdSetStencilOp(cmd, VK_STENCIL_FACE_FRONT_BIT, VkStencilOp(rsd.front.fail), VkStencilOp(rsd.front.pass),
                          VkStencilOp(rsd.front.depth_fail), VkCompareOp(rsd.front.compare));
        vkCmdSetStencilOp(cmd, VK_STENCIL_FACE_BACK_BIT, VkStencilOp(rsd.back.fail), VkStencilOp(rsd.back.pass),
                          VkStencilOp(rsd.back.depth_fail), VkCompareOp(rsd.back.compare));
        ds.dyn_key = dkey;
    }
    if(!ds.valid||ds.raw_state!=dr.state||ds.raw_stencil_ref!=dr.stencil_ref){
        uint32_t sref, swm;
        stencil_dynamic(render_state_of(dr.state), dr.stencil_ref, sref, swm);
        const uint32_t cmask = dr.stencil_ref >> 8 & 0xFF;
        if (!ds.valid || ds.sref != sref) vkCmdSetStencilReference(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, sref), ds.sref = sref;
        if (!ds.valid || ds.cmask != cmask) vkCmdSetStencilCompareMask(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, cmask), ds.cmask = cmask;
        if (!ds.valid || ds.wmask != swm) vkCmdSetStencilWriteMask(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, swm), ds.wmask = swm;
        ds.raw_state=dr.state;ds.raw_stencil_ref=dr.stencil_ref;
    }
    if (!ds.valid || ds.bias[0] != dr.poly_offset || ds.bias[1] != dr.poly_scale)
        vkCmdSetDepthBias(cmd, dr.poly_offset, 0.0f, dr.poly_scale), ds.bias[0] = dr.poly_offset, ds.bias[1] = dr.poly_scale;
    if (!ds.valid) ds.ib = VK_NULL_HANDLE;
    ds.valid = true;
    lap(r.t_state);
    const bool predicated = rc().pred_cur >= 0 && ctx.conditional_rendering && pred_buf.buf;
    if (predicated) {
        VkConditionalRenderingBeginInfoEXT cr{VK_STRUCTURE_TYPE_CONDITIONAL_RENDERING_BEGIN_INFO_EXT};
        cr.buffer = pred_buf.buf;
        cr.offset = uint64_t(rc().pred_cur) * 4;
        cr.flags = rc().pred_invert ? VK_CONDITIONAL_RENDERING_INVERTED_BIT_EXT : 0;
        vkCmdBeginConditionalRenderingEXT(cmd, &cr);
        ++r.predicated;
    }
    if (indexed) {
        if (ds.ib != index_buf || ds.ioff != ioff || ds.itype != itype)
            vkCmdBindIndexBuffer(cmd, index_buf, ioff, itype), ds.ib = index_buf, ds.ioff = ioff, ds.itype = itype;
        if (lt_on) lt_ref(index_buf, ioff);
        // A native indexed run with identical immutable resources and state
        // needs no repeated pipeline, geometry or descriptor resolution.
        // Keep draw order; direct emission is the safe default. The optional
        // multi-draw path additionally collapses the Vulkan API calls.
        std::array<VkDrawIndexedIndirectCommand,64> batch;
        size_t n=1;
        batch[0]={count,std::max(1u,dr.instances),first_index,vertex_offset,0};
        static const bool batch_on=[]{
            const char* v=std::getenv("D1_NG_DRAW_BATCH");return !v||std::atoi(v)!=0;
        }();
        static const bool indirect_on=[]{
            const char* v=std::getenv("D1_NG_MULTI_DRAW");return v&&std::atoi(v)!=0;
        }();
        if(batch_on&&consumed&&followers&&available&&!predicated&&!rc().lr&&
           !debug&&st.frames!=passlog_frame&&ige_whole&&whole_vmask==vmask&&
           !need_vrange&&dr.prim!=0x13&&vertex_offset==0){
            uint32_t first;
            if(native_index_range(dr,first)&&first==first_index){
                const size_t cap=std::min(available,batch.size()-1);
                for(;n<=cap;++n){
                    const Draw& next=*followers[n-1];
                    if(!same_native_draw_state(dr,next)||!native_index_range(next,first))break;
                    batch[n]={next.count,std::max(1u,next.instances),first,0,0};
                }
            }
        }
        bool indirect=false;
        if(n>1&&indirect_on&&ctx.multi_draw_indirect&&n<=ctx.props.limits.maxDrawIndirectCount){
            const auto off=rec_ring(r,n*sizeof(batch[0]),4);
            if(off!=UINT64_MAX){
                std::memcpy(ring.map+off,batch.data(),n*sizeof(batch[0]));
                vkCmdDrawIndexedIndirect(cmd,ring.buf,off,uint32_t(n),sizeof(batch[0]));
                indirect=true;++r.indirect_batches;
            }
        }
        if(!indirect)for(size_t i=0;i<n;++i){
            const auto& b=batch[i];
            vkCmdDrawIndexed(cmd,b.indexCount,b.instanceCount,b.firstIndex,b.vertexOffset,b.firstInstance);
        }
        if(n>1){*consumed=n;r.batched_draws+=n-1;r.draws+=n-1;}
    } else {
        vkCmdDraw(cmd, count, std::max(1u, dr.instances), dr.first_vertex, 0);
    }
    if (predicated) vkCmdEndConditionalRenderingEXT(cmd);
    ++r.draws;
    if (rc().pass_meta >= 0 && rc().cur != UINT32_MAX) {
        Sub::PassMeta& m = subs[rc().cur].passes[size_t(rc().pass_meta)];
        ++m.draws;
        if (p->ps && p->ps->res.uses_branches) ++m.branchy;
    }
    static const bool drawstats = std::getenv("D1_NG_DRAWSTATS") != nullptr;
    if (!r.parallel && drawstats && st.frames == passlog_frame) {
        auto& e = frame_draws[uint64_t(dr.ps) ^ uint64_t(dr.vs) << 20];
        e.first += 1, e.second += std::max(1u, dr.instances) * uint64_t(count);
    }
    lap(r.t_cmd);
}

// Resources first (copies cannot run inside a render pass): targets, then textures (each
// distinct target set and T# once per recording: thousands of draws share a few).
// A record the engine just filled (its target, then its T#): its image is made now, in the shared
// upload slot ahead of every list that renders to it or samples it, and published for the draws.
void Renderer::record_filled(const uint32_t* rec) {
    const uint32_t id = rec[5];
    if (!rec0.load(std::memory_order_relaxed)) {
        // (records follow a 0x18-byte header; the region base is at the table's +0x155D0)
        const uint64_t r0 = reinterpret_cast<uint64_t>(rec) - uint64_t(id) * 0xE0;
        rec_region_base = r0 - 0x18 + 0x155D0;
        rec_n = 0x60;  // (0081a650 initialises 96 records)
        rec0.store(r0, std::memory_order_release);
    }
    if (id >= rec_n) return;
    const bool depth = (rec[0] & 0x100000) != 0;
    uint32_t rt[13];
    if (depth) std::memcpy(rt, rec + 0x15, 52);
    else std::memcpy(rt, rec + 0x22, 44);
    Recorder* const prev = tr;
    tr = &up_rec;
    up_rec.lr = true;
    if (up_rec.cur == UINT32_MAX) up_rec.submit_no = submit_seq.load(), begin_record();
    ++rec_fills;
    const uint64_t before = st.targets;
    from_record = true;
    Image* img = up_rec.cur == UINT32_MAX ? nullptr : depth ? depth_target(rt, false) : color_target(rt, false);
    from_record = false;
    tr = prev;
    if (st.targets != before) ++rec_made;
    if (!img) return;
    rec_targets[reg_key(rt, depth)] = img;
    // A depth record's T# reads the stencil when 0081a330 built it from the stencil plane.
    const bool stencil = depth && img->stencil && (rec[0] & 0x20000) && (rec[0x21] & 0xFFFF) != 0 &&
                         fmt::decode_tsharp(rec + 0x2D).base != img->base;
    if (rec[0] & 0x20000) publish_desc(rec + 0x2D, reinterpret_cast<uintptr_t>(img) | (stencil ? 2 : 0));
    const uint32_t bytes = rec[0x14];
    const uint64_t addr = *reinterpret_cast<const uint64_t*>(rec + 0x10);
    if (bytes) {
        const uint64_t region = *reinterpret_cast<const uint64_t*>(rec_region_base);
        if (region && addr >= region && addr < region + 0x1C200000ull) ++rec_region; else ++rec_out;
        const double ratio = double(img->mem.size) / double(bytes);
        if (ratio > 1.0) ++rec_over;
        rec_ratio_max = std::max(rec_ratio_max, ratio);
    }
}
void Renderer::publish_desc(const uint32_t* t, uintptr_t img) {
    const uint64_t h = hash_bytes(t, 32);
    DescEntry* slot = nullptr;
    for (size_t p = 0; p < 16; ++p) {  // (the same words, else an empty entry, else the home entry)
        DescEntry& e = descs[(h + p) & (kDescEntries - 1)];
        const uintptr_t cur = e.img.load(std::memory_order_relaxed);
        if (cur && std::memcmp(e.words, t, 32) == 0) { slot = &e; break; }
        if (!cur && !slot) slot = &e;
    }
    if (!slot) slot = &descs[h & (kDescEntries - 1)];
    if (slot->img.load(std::memory_order_relaxed) == img && std::memcmp(slot->words, t, 32) == 0) return;
    slot->seq.fetch_add(1, std::memory_order_acq_rel);  // (odd: being written)
    std::atomic_thread_fence(std::memory_order_release);
    std::memcpy(slot->words, t, 32);
    slot->img.store(img, std::memory_order_relaxed);
    slot->seq.fetch_add(1, std::memory_order_release);
    desc_gen.fetch_add(1, std::memory_order_release);
}
uintptr_t Renderer::find_desc(const uint32_t* t) const {
    const uint64_t h = hash_bytes(t, 32);
    for (size_t p = 0; p < 16; ++p) {
        const DescEntry& e = descs[(h + p) & (kDescEntries - 1)];
        for (;;) {
            const uint32_t s0 = e.seq.load(std::memory_order_acquire);
            if (s0 & 1) continue;
            const uintptr_t img = e.img.load(std::memory_order_relaxed);
            uint32_t w[8];
            std::memcpy(w, e.words, 32);
            std::atomic_thread_fence(std::memory_order_acquire);
            if (e.seq.load(std::memory_order_relaxed) != s0) continue;
            if (!img) return 0;
            if (std::memcmp(w, t, 32) == 0) return img;
            break;
        }
    }
    return 0;
}
// A T#-only record (no target of its own; 008187e0 with the descriptor's flag 0x10): it reads memory
// another record's target renders, in its own format. Which target is settled here, at its fill.
void Renderer::record_tsharp_only(const uint32_t* rec) {
    Image* img = nullptr;
    bool stencil = false;
    const auto ts = fmt::decode_tsharp(rec + 0x2D);
    if (auto sit = stencil_by_base.find(ts.base); sit != stencil_by_base.end() && sit->second->stencil) img = sit->second, stencil = true;
    else img = target_for(ts);
    ++rec_tsharp_only;
    if (img) publish_desc(rec + 0x2D, reinterpret_cast<uintptr_t>(img) | (stencil ? 2 : 0));
}
void Renderer::record_released(const uint32_t* rec) {
    const uint32_t id = rec[5];
    if (!rec0.load(std::memory_order_relaxed) || id >= rec_n) return;
    ++rec_releases;
}

// The submission's resources before its lists record: targets, then each draw's texture views. The
// views come from the native texture table and the per-thread caches, so that part runs without the
// renderer lock (lk unlocked, relock() to take it again); textures that are not engine textures
// (render targets, CPU-written) are prepared under it afterwards, in the shared upload slot.
void Renderer::pre_pass(Draw* const* draws, size_t count, std::unique_lock<std::mutex>& lk,
                        const std::function<void()>& relock) {
    const uint64_t tp = now_ns();
    apply_cpu_writes();
    if (reload_all) {
        reload_all = false;
        for (auto& [k, img] : textures)
            bury(std::move(img));
        textures.clear();++views_gen;
        log("native renderer: dropped every texture (D1_NG_SNAP_RELOAD)");
    }
    // resources first (copies cannot run inside a render pass): targets, then textures
    // (each distinct target set and T# once per submission: thousands of draws share a few)
    const uint64_t t_tgt0 = now_ns();
    t_pre_writes+=t_tgt0-tp;
    if (up_rec.cur != UINT32_MAX) {  // (otherwise the run loop creates them in the list itself)
        const Draw* prev_d = nullptr;
        for (size_t i = 0; i < count; ++i) {
            Draw* d = draws[i];
            if (d->kind != Draw::Indexed && d->kind != Draw::Auto && d->kind != Draw::Clear) continue;
            if (prev_d && std::memcmp(prev_d->color, d->color, sizeof d->color) == 0 &&
                std::memcmp(prev_d->depth, d->depth, sizeof d->depth) == 0)
                continue;
            prev_d = d;
            for (int i = 0; i < 5; ++i) color_target(d->color[i], false);
            depth_target(d->depth, false);
        }
    }
    lk.unlock();
    const uint64_t t_free = now_ns();
    static thread_local std::vector<const uint32_t*> later;
    later.clear();
    uint64_t stage_reuse = 0, unused_slots = 0;
    const uint64_t t_views=now_ns();
    st.t_tgt+=t_views-t_tgt0;
    struct Seen { uint64_t key, sub, res; const uint32_t* words; ViewHandle native; bool resolved=false; };
    static thread_local std::vector<Seen> seen(1u << 13);
    // Persistent material-view cache across ordered segments. Registered
    // assets have no target dependencies. Each image owns a lifetime token
    // invalidated before retirement; unrelated uploads do not flush the cache.
    // Source epoch and every view word must still match.
    // A submission can contain several resource-write boundaries. A descriptor
    // seen before one of them must be checked again in the next segment.
    static thread_local uint64_t preparation_epoch = 0;
    const uint64_t epoch = ++preparation_epoch;
    const Draw* prior=nullptr;
    for (size_t di = 0; di < count; ++di) {
        Draw* d = draws[di];
        if(d->kind!=Draw::Indexed&&d->kind!=Draw::Auto)continue;
        d->native_geo_mask=d->geo_captured;
        if(!d->material_ready){
            const uint64_t t_ident=now_ns();
            d->shader_res[0]=d->vs&&opt.res_current?opt.res_current(uint64_t(d->vs)):0;
            d->shader_res[1]=d->ps&&opt.res_current?opt.res_current(uint64_t(d->ps)):0;
            const uint64_t t_mask=now_ns();
            d->active_tex_mask[0]=d->tex_mask[0]&shader_slots(shader_tex_mask64(d->vs,true,d->shader_res[0]));
            d->active_tex_mask[1]=d->tex_mask[1]&shader_slots(shader_tex_mask64(d->ps,false,d->shader_res[1]));
            t_pre_shader_ident+=t_mask-t_ident;t_pre_shader_mask+=now_ns()-t_mask;
            d->native_tex_ready[0]=d->native_tex_ready[1]=0;
            d->tex_filter_mask[0]=d->tex_filter_mask[1]=0;
        }
        // A registered descriptor has one authoritative resolution per
        // ordered segment, including a failed resolution. The recording path
        // must not repeat thousands of lookups for the same missing image.
        auto use_native=[&](int stage,uint32_t slot,const ViewHandle& vh){
            const uint16_t bit=uint16_t(1u<<slot);
            d->native_tex_ready[stage]|=bit;
            d->tex_view[stage][slot]=vh.id;
            d->tex_dk[stage][slot]=uint8_t((vh.dim&3)|((vh.kind&3)<<2));
            if(vh.filterable)d->tex_filter_mask[stage]|=bit;
        };
        unused_slots+=std::popcount(uint32_t(d->tex_mask[0]&~d->active_tex_mask[0]))+
                              std::popcount(uint32_t(d->tex_mask[1]&~d->active_tex_mask[1]));
        for (int s = 0; s < 2; ++s){
            const auto mask=d->active_tex_mask[s];
            if(d->native_tex_ready[s]==mask)continue;  // all resolved at capture
            // The material is unchanged across adjacent mesh draws.
            // Copy native bindings as a block rather than hash/probe each
            // descriptor. Restrict reuse to fully resident registered stages.
            if(prior&&mask&&prior->native_tex_ready[s]==mask&&same_tex_stage(*d,*prior,s,mask)){
                d->native_tex_ready[s]=mask;
                d->tex_filter_mask[s]=prior->tex_filter_mask[s];
                std::memcpy(d->tex_view[s],prior->tex_view[s],sizeof d->tex_view[s]);
                std::memcpy(d->tex_dk[s],prior->tex_dk[s],sizeof d->tex_dk[s]);
                ++stage_reuse;
                continue;
            }
            for (uint32_t mask = d->active_tex_mask[s]&~d->native_tex_ready[s]; mask; mask &= mask - 1) {
                    const uint32_t i = __builtin_ctz(mask);
                    const uint32_t* t = d->tex[s][i];
                    const uint64_t res=d->tex_res[s][i];
                    const uint64_t k=hash_bytes(t,32)^res;
                    const size_t home=k&(seen.size()-1);
                    Seen* vacant=nullptr;
                    Seen* already=nullptr;
                    // Probe nearby entries instead of repeatedly evicting an
                    // unrelated descriptor that happens to hash to this slot.
                    // Draws own these immutable words for this entire segment.
                    for(size_t p=0;p<4;++p){
                        auto& e=seen[(home+p)&(seen.size()-1)];
                        if(e.sub!=epoch){if(!vacant)vacant=&e;continue;}
                        if(e.key==k&&e.res==res&&std::memcmp(e.words,t,32)==0){already=&e;break;}
                    }
                    if(already){if(already->resolved)use_native(s,i,already->native);continue;}
                    if(!vacant)vacant=&seen[home];
                    *vacant={k,epoch,res,t,{},false};
                    // Engine textures: resolved once per descriptor per segment through the native table.
                    if(ViewHandle vh;native_texture_view(d->tex_obj[s][i],res,t,slot_dim(t),vh)){
                        vacant->native=vh;vacant->resolved=true;
                        use_native(s,i,vh);
                        continue;
                    }
                    // An engine texture is owned by its object (native_texture_view above); one
                    // the native table does not own is not drawn from guest memory either.
                    if(res){
                        ++ntex_unowned_draws;
                        continue;
                    }
                    if (d->tex_target[s][i]) continue;  // (a record's target, taken at the draw call)
                    later.push_back(t);  // (render targets and CPU-written textures: under the lock, below)
                }
        }
        prior=d;
    }
    lr_pre_free += now_ns() - t_free;
    relock();
    native_stage_reuse += stage_reuse, unused_texture_slots += unused_slots;
    tr = &up_rec;
    if (up_rec.cur == UINT32_MAX) begin_record();
    if (up_rec.cur != UINT32_MAX) {
        for (const uint32_t* t : later) {
            const uint64_t b = fmt::decode_tsharp(t).base;
            const bool possible_target=target_bases.count(b)!=0;
            // Preparing a later attachment must not publish it as
            // the owner of memory sampled by an earlier draw.
            const bool is_target=possible_target&&(target_by_base.count(b)||stencil_by_base.count(b));
            if(!is_target||!target_current(b))upload_texture(t);
        }
        if (std::getenv("D1_PROBE_STALE"))  // (probe: the CPU writes every such texture again right after its copy)
            for (const uint32_t* t : later)
                if (auto it2 = textures.find(tex_key(t, 0)); it2 != textures.end() && it2->second) it2->second->stale = true;
        // An engine buffer the loader has not uploaded yet when the draw was captured: upload it
        // now, from the bytes the engine handed over at bind, ahead of this list.
        for (size_t di = 0; di < count; ++di) {
            Draw& d = *draws[di];
            if (d.kind != Draw::Indexed && d.kind != Draw::Auto) continue;
            auto prepare = [&](unsigned slot, const Draw::Res& r) {
                if ((d.native_geo_mask >> slot & 1) || !r.id || !r.size || !r.object) return;
                Draw::NativeGeometry g{};
                if (!native_buffer(r, g) && native_buffer_upload(r.object, uint32_t(r.id >> 32), true)) {
                    ++nbuf_first_use;
                    native_buffer(r, g);
                }
                if (g.buffer) d.native_geo[slot] = g, d.native_geo_mask |= 1u << slot;
            };
            if (d.kind == Draw::Indexed) prepare(16, d.ires);
            if (d.inline_vertices.empty())
                for (unsigned slot = 0; slot < 16; ++slot) prepare(slot, d.vres[slot]);
        }
        flush_uploads();
    }
    const uint64_t end=now_ns();
    t_pre_views+=end-t_views;st.t_pre+=end-tp;
}



// ---------------------------------------------------------------------------- loader
// Engine resources are prepared when the engine binds or moves them, on this thread: textures
// are detiled without the renderer's lock and committed (image, staging copy in the shared
// upload slot) under it; buffers go to the geometry cache. A job whose resource changed again
// (another epoch) before it was done is dropped. Draws that need a resource first still
// upload it themselves; the loader then finds it done.
void Renderer::start_loader() {
    load_on=opt.res_current!=nullptr;
    if (!load_on) return;
    loader = std::thread([this] {
        for (;;) {
            LoadJob j;
            {
                std::unique_lock lk(load_m);
                load_cv.wait(lk,[&]{return !load_q.empty();});
                j=std::move(load_q.front());load_q.pop_front();
            }
            const uint64_t t0 = now_ns();
            if (opt.res_current(j.obj) != j.res) ++ld_stale;
            else load_shader(j);
            ld_ns += now_ns() - t0;
            {
                std::lock_guard lk(load_m);
                load_pending.erase(load_key(j));
            }
        }
    });
    loader.detach();
    log("native renderer: engine resources are prepared on the native asset loader when the engine loads or moves them");
    ntex_on = true;
    std::thread([this] {
        uint64_t last_sweep = now_ns();
        for (;;) {
            NativeTextureJob j;
            std::pair<uint64_t, uint32_t> buf{0, 0};
            {
                std::unique_lock lk(ntex_qm);
                ntex_cv.wait_for(lk, std::chrono::seconds(1), [&] { return !ntex_q.empty() || !nbuf_q.empty(); });
                // Buffers first: they are small, and a draw without its geometry draws nothing.
                if (!nbuf_q.empty()) { buf = nbuf_q.front(); nbuf_q.pop_front(); }
                else if (!ntex_q.empty()) { j = std::move(ntex_q.front()); ntex_q.pop_front(); }
            }
            if (buf.first) {
                std::lock_guard lk(m);
                native_buffer_upload(buf.first, buf.second);
            }
            if (j.obj) {
                const uint64_t t0 = now_ns();
                native_texture_load(j);
                ntex_ns += now_ns() - t0;
            }
            if (now_ns() - last_sweep > 2000000000ull) {
                native_texture_sweep();
                { std::lock_guard lk(m); native_buffer_sweep(); }
                last_sweep = now_ns();
            }
        }
    }).detach();
    log("native renderer: engine textures are owned by engine object, one image each, built from the engine's bind and mip events");
}



// ---- Native textures -----------------------------------------------------------------------
// The tiled layout a texture descriptor describes: every level, array slice and cube face.
static bool native_texture_surface(const fmt::TSharp& ts, const fmt::FormatInfo& fi, tiling::Surface& sf) {
    if (!ts.base || !fi.bpp || fi.bpp % 8 || fi.bpp == 96 || ts.width > 16384 || ts.height > 16384) return false;
    const bool is3d = ts.type == 10, cube = ts.type == 11;
    sf.tile_mode = ts.tiling; sf.bpp = fi.bpp; sf.block = fi.block; sf.pow2 = ts.pow2;
    sf.width = ts.width; sf.height = ts.height; sf.pitch = ts.pitch;
    sf.depth = is3d ? ts.depth : 1;
    sf.layers = (ts.type == 12 || ts.type == 13 || cube) ? ts.last_array + 1 : 1;
    if (cube) sf.layers = std::max(6u, sf.layers - sf.layers % 6);
    sf.stored_layers = cube ? ts.depth * 6u : (ts.type == 12 || ts.type == 13) ? ts.depth : 1u;
    sf.levels = std::min(ts.last_level + 1, tiling::kMaxMips);
    tiling::layout(sf);
    return sf.total_size != 0;
}

// Engine thread, inside the bind or resident-mips callback, right after the engine wrote the
// texture's new descriptor: its source bytes are valid now. Copy exactly what the descriptor
// describes and hand it to the native texture loader. A move keeps the contents, and dropping
// the top mip keeps mips 1.. as they are, so neither copies anything.
void Renderer::native_texture_event(uint64_t obj, uint64_t res, bool moved) {
    if (!ntex_on || obj < 0x10000 || !res || guest_region_extent(obj) < 0x44) return;
    const uint64_t t0 = now_ns();
    ++ntex_events;
    NativeTextureJob j;
    j.obj = obj; j.res = res;
    std::memcpy(j.words, reinterpret_cast<const void*>(obj), 32);
    const auto* tag = reinterpret_cast<const uint8_t*>(obj);
    std::memcpy(&j.full_w, tag + 0x28, 2);
    std::memcpy(&j.full_h, tag + 0x2a, 2);
    std::memcpy(&j.full_d, tag + 0x2c, 2);
    j.full_mips = tag[0x31];
    j.streamed = tag[0x34] != 0 && j.full_mips > 1;
    const auto ts = fmt::decode_tsharp(j.words);
    const auto fi = fmt::data_format(ts.dfmt);
    tiling::Surface sf;
    if (!native_texture_surface(ts, fi, sf) || fmt::vk_format(ts.dfmt, ts.nfmt) == VK_FORMAT_UNDEFINED) {
        ++ntex_rejected;
        return;
    }
    const bool full = !j.streamed || (ts.width == j.full_w && ts.height == j.full_h);
    const uint32_t id = uint32_t(res >> 32);
    bool copy = true, known = false;
    {
        std::shared_lock lk(ntex_mu);
        const auto it = ntex.find(obj);
        known = it != ntex.end();
        if (it != ntex.end() && it->second.id == id && it->second.top != 0xff) {
            if (moved) return;
            if (!full && it->second.top <= 1) copy = false;
        }
    }
    if (copy) {
        MappingSpans spans;
        if (sf.total_size > (256ull << 20) || !guest_capture_read_spans(ts.base, sf.total_size, spans)) {
            ++ntex_rejected;
            return;
        }
        j.tiled.resize(sf.total_size);
        if (!guest_copy_current_spans(ts.base, sf.total_size, spans, j.tiled.data())) {
            ++ntex_rejected;
            return;
        }
    }
    ntex_snapshot_ns += now_ns() - t0;
    if (!known) {
        // Announce the object now: from here on its draws resolve only through this table,
        // even before the loader has uploaded anything.
        std::unique_lock lk(ntex_mu);
        auto& e = ntex[obj];
        if (!e.img) e.id = id;
        ++ntex_gen;
    }
    {
        std::lock_guard lk(ntex_qm);
        ntex_q.push_back(std::move(j));
    }
    ntex_cv.notify_one();
}

// Native texture loader thread: detile, create the image the first time, upload.
void Renderer::native_texture_load(NativeTextureJob& j) {
    const uint32_t id = uint32_t(j.res >> 32);
    if (j.tiled.empty()) {
        std::lock_guard lk(m);
        std::unique_lock w(ntex_mu);
        const auto it = ntex.find(j.obj);
        if (it != ntex.end() && it->second.id == id && it->second.top != 0xff) {
            it->second.top = std::max<uint8_t>(it->second.top, 1);
            ++ntex_drops;
            ++ntex_gen;
        }
        return;
    }
    const auto ts = fmt::decode_tsharp(j.words);
    const auto fi = fmt::data_format(ts.dfmt);
    const VkFormat f = fmt::vk_format(ts.dfmt, ts.nfmt);
    tiling::Surface sf;
    if (!native_texture_surface(ts, fi, sf) || j.tiled.size() != sf.total_size) { ++ntex_rejected; return; }
    const bool is3d = ts.type == 10, cube = ts.type == 11;
    const bool full = !j.streamed || (ts.width == j.full_w && ts.height == j.full_h);
    const uint32_t dst0 = full ? 0 : 1;
    const uint32_t full_w = j.streamed ? j.full_w : ts.width;
    const uint32_t full_h = j.streamed ? j.full_h : ts.height;
    const uint32_t full_d = is3d ? (j.streamed ? std::max<uint32_t>(1, j.full_d) : ts.depth) : 1;
    const uint32_t levels = j.streamed ? j.full_mips : sf.levels;
    if (!full_w || !full_h || !levels || levels > tiling::kMaxMips || dst0 >= levels) { ++ntex_rejected; return; }
    const uint32_t n = std::min(sf.levels, levels - dst0);

    // Every level the descriptor describes, linear, at the descriptor's own dimensions.
    const uint32_t bytes = fi.bpp / 8, block = fi.block ? 4 : 1;
    auto elems = [block](uint32_t v) { return (v + block - 1) / block; };
    std::vector<uint64_t> soff(sf.levels), ssize(sf.levels);
    uint64_t stotal = 0;
    for (uint32_t lv = 0; lv < sf.levels; ++lv) {
        const uint32_t slices = is3d ? std::max(1u, sf.depth >> lv) : sf.layers;
        ssize[lv] = uint64_t(elems(std::max(1u, ts.width >> lv))) * elems(std::max(1u, ts.height >> lv)) * bytes * slices;
        soff[lv] = stotal;
        stotal += (ssize[lv] + 15) & ~15ull;
    }
    static thread_local std::vector<uint8_t> linear;
    linear.resize(stotal);
    const uint32_t missing = first_missing_mip(ts, fi, sf, is3d, j.tiled.data());
    for (uint32_t lv = 0; lv < std::min(missing, sf.levels); ++lv)
        tiling::detile(sf, lv, j.tiled.data(), linear.data() + soff[lv]);
    if (missing < sf.levels) fill_missing_mips(missing, linear.data(), soff, ssize, ts, fi, sf, is3d);

    // Destination levels dst0..dst0+n-1 of the full image. A compressed low descriptor is
    // rounded up to whole blocks, so a source level can be wider than its destination.
    std::vector<uint64_t> doff(n);
    uint64_t dtotal = 0;
    for (uint32_t k = 0; k < n; ++k) {
        const uint32_t dl = dst0 + k;
        const uint32_t sw = elems(std::max(1u, ts.width >> k)), sh = elems(std::max(1u, ts.height >> k));
        const uint32_t dw = elems(std::max(1u, full_w >> dl)), dh = elems(std::max(1u, full_h >> dl));
        const uint32_t ss = is3d ? std::max(1u, sf.depth >> k) : sf.layers;
        const uint32_t ds = is3d ? std::max(1u, full_d >> dl) : sf.layers;
        if (sw < dw || sh < dh || ss != ds) { ++ntex_rejected; return; }
        doff[k] = dtotal;
        dtotal += (uint64_t(dw) * dh * bytes * ds + 15) & ~15ull;
    }

    // The table lock is held only to look up and to publish; draws resolve views through it.
    std::lock_guard lk(m);
    Recorder* const previous = tr;
    struct Restore { Recorder* p; ~Restore() { tr = p; } } restore{previous};
    tr = &up_rec;
    up_rec.lr = true;
    if (up_rec.cur == UINT32_MAX) up_rec.submit_no = submit_seq.load(), begin_record();
    if (up_rec.cur == UINT32_MAX) { ++ntex_rejected; return; }
    Image* target = nullptr;
    {
        std::shared_lock r(ntex_mu);
        const auto it = ntex.find(j.obj);
        if (it != ntex.end()) {
            const Image* cur = it->second.img.get();
            if (cur && it->second.id == id && cur->format == f && cur->w == full_w && cur->h == full_h &&
                cur->d == full_d && cur->layers == sf.layers && cur->levels == levels && cur->cube == cube &&
                cur->is3d == is3d)
                target = it->second.img.get();
        }
    }
    std::unique_ptr<Image> fresh;
    if (!target) {
        fresh = make_image(f, full_w, full_h, full_d, sf.layers, levels, cube, is3d, false, false);
        if (!fresh) { ++ntex_rejected; return; }
        target = fresh.get();
    }
    Buffer sb;
    const bool prefer_own = (ring_head - ring_oldest) + dtotal > (ring.size / 2);
    uint64_t base_off = prefer_own ? UINT64_MAX : ring_alloc(std::max<uint64_t>(dtotal, 16), 256);
    const bool own = base_off == UINT64_MAX;
    if (!own) sb = ring, sb.map = ring.map + base_off;
    else sb = make_buffer(std::max<uint64_t>(dtotal, 16), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true), base_off = 0;
    if (!sb.map) { if (fresh) bury(std::move(fresh)); ++ntex_rejected; return; }
    std::vector<VkBufferImageCopy> regions(n);
    for (uint32_t k = 0; k < n; ++k) {
        const uint32_t dl = dst0 + k;
        const uint32_t sw = elems(std::max(1u, ts.width >> k)), sh = elems(std::max(1u, ts.height >> k));
        const uint32_t dw = elems(std::max(1u, full_w >> dl)), dh = elems(std::max(1u, full_h >> dl));
        const uint32_t slices = is3d ? std::max(1u, full_d >> dl) : sf.layers;
        const uint8_t* src = linear.data() + soff[k];
        uint8_t* dst = sb.map + doff[k];
        if (sw == dw && sh == dh) std::memcpy(dst, src, uint64_t(dw) * dh * bytes * slices);
        else for (uint32_t z = 0; z < slices; ++z)
            for (uint32_t y = 0; y < dh; ++y)
                std::memcpy(dst + (uint64_t(z) * dh + y) * dw * bytes, src + (uint64_t(z) * sh + y) * sw * bytes,
                            uint64_t(dw) * bytes);
        VkBufferImageCopy& r = regions[k];
        r.bufferOffset = base_off + doff[k];
        r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, dl, 0, is3d ? 1u : sf.layers};
        r.imageExtent = {std::max(1u, full_w >> dl), std::max(1u, full_h >> dl), is3d ? std::max(1u, full_d >> dl) : 1u};
    }
    before_upload(target);
    vkCmdCopyBufferToImage(rc().cmd, sb.buf, target->image, VK_IMAGE_LAYOUT_GENERAL, n, regions.data());
    if (own) subs[rc().cur].staging.push_back(sb);
    flush_uploads();
    std::unique_ptr<Image> old;
    {
        std::unique_lock w(ntex_mu);
        auto& e = ntex[j.obj];
        if (fresh) {
            old = std::move(e.img);
            e.img = std::move(fresh);
            e.id = id;
            e.streamed = j.streamed;
            ++ntex_created;
        }
        e.top = uint8_t(dst0);
        ++ntex_gen;
    }
    if (old) { bury(std::move(old)); ++ntex_retired; }
    ++ntex_uploads;
    ntex_bytes += dtotal;
}

// An engine texture object whose identity is gone (its package was unloaded, or the object now
// holds another resource) no longer owns its image.
void Renderer::native_texture_sweep() {
    if (!opt.res_current) return;
    std::lock_guard lk(m);
    std::unique_lock w(ntex_mu);
    for (auto it = ntex.begin(); it != ntex.end();) {
        const uint64_t cur = opt.res_current(it->first);
        if (cur && uint32_t(cur >> 32) == it->second.id) { ++it; continue; }
        bury(std::move(it->second.img));
        ++ntex_retired;
        it = ntex.erase(it);
        ++ntex_gen;
    }
}

// The draw's descriptor is the one the engine had bound when the draw was captured: full
// size (the top mip is wanted) or the half-size low chain. A top mip that has not arrived yet
// is shown from mip 1, as the engine itself would before the sharp mip streams in.
bool Renderer::native_texture_view(uint64_t obj, uint64_t res, const uint32_t* t, gcn::TexDim dim, ViewHandle& out) {
    if (!ntex_on || !obj || !res) return false;
    const auto ts = fmt::decode_tsharp(t);
    VkComponentMapping comp{swz(ts.dst_sel & 7), swz(ts.dst_sel >> 3 & 7), swz(ts.dst_sel >> 6 & 7),
                            swz(ts.dst_sel >> 9 & 7)};
    // A per-thread cache of resolved views: valid until any texture's image or mips change.
    struct CacheEntry { const Renderer* owner; uint64_t obj, res, gen; uint32_t words[8]; uint8_t dim; ViewHandle vh; bool owned; };
    static thread_local std::vector<CacheEntry> cache(1u << 14);
    ++ntex_lookups;
    const uint64_t gen = ntex_gen.load(std::memory_order_acquire);
    auto& ce = cache[(mix(obj, res) ^ hash_bytes(t, 32) ^ uint64_t(dim)) & (cache.size() - 1)];
    if (ce.owner == this && ce.gen == gen && ce.obj == obj && ce.res == res && ce.dim == uint8_t(dim) &&
        std::memcmp(ce.words, t, 32) == 0) {
        if (!ce.owned) return false;
        out = ce.vh;
        return true;
    }
    ++ntex_misses;
    auto remember = [&](bool owned, const ViewHandle& vh) {
        ce.owner = this; ce.obj = obj; ce.res = res; ce.gen = gen; ce.dim = uint8_t(dim); ce.owned = owned; ce.vh = vh;
        std::memcpy(ce.words, t, 32);
    };
    Image* img = nullptr;
    uint32_t first = 0;
    {
        std::shared_lock r(ntex_mu);
        const auto it = ntex.find(obj);
        if (it == ntex.end()) { ++ntex_unowned; remember(false, {}); return false; }  // not an engine texture
        if (!it->second.img || it->second.top == 0xff || it->second.id != uint32_t(res >> 32)) {
            const uint8_t kind = ts.nfmt == 4 ? 1u : ts.nfmt == 5 ? 2u : 0u;
            out = {dummy_views[int(dim) * 3 + kind], 0, uint8_t(dim), kind, kind == 0};
            ++ntex_unready;
            return true;
        }
        img = it->second.img.get();
        const bool low = it->second.streamed && !(ts.width == img->w && ts.height == img->h);
        first = (low ? 1u : 0u) + std::max(ts.base_level, (ts.min_lod + 255) >> 8);
        first = std::min(std::max<uint32_t>(first, it->second.top), img->levels - 1);
        // Existing views are only read here; they are created under the exclusive lock.
        if (const ViewHandle* vh = existing_view(img, view_type(dim), comp, first)) { out = *vh; remember(true, out); return true; }
    }
    std::unique_lock w(ntex_mu);
    const auto it = ntex.find(obj);
    if (it == ntex.end() || it->second.img.get() != img) {
        const uint8_t kind = ts.nfmt == 4 ? 1u : ts.nfmt == 5 ? 2u : 0u;
        out = {dummy_views[int(dim) * 3 + kind], 0, uint8_t(dim), kind, kind == 0};
        return true;
    }
    out = view(img, view_type(dim), comp, first, false);
    remember(true, out);
    return true;
}

// Engine thread, at capture: everything about the draw's material that does not depend on render
// targets bound later. Unregistered textures (render targets, CPU-written dynamic textures) are left
// to the recording pass, which knows the targets.
void Renderer::resolve_material(Draw* d, unsigned parts) {
    if (d->kind != Draw::Indexed && d->kind != Draw::Auto) return;
    if (parts & kMaterialTextures) {
        d->shader_res[0] = d->vs && opt.res_current ? opt.res_current(uint64_t(d->vs)) : 0;
        d->shader_res[1] = d->ps && opt.res_current ? opt.res_current(uint64_t(d->ps)) : 0;
        d->active_tex_mask[0] = d->tex_mask[0] & shader_slots(shader_tex_mask64(d->vs, true, d->shader_res[0]));
        d->active_tex_mask[1] = d->tex_mask[1] & shader_slots(shader_tex_mask64(d->ps, false, d->shader_res[1]));
        d->native_tex_ready[0] = d->native_tex_ready[1] = 0;
        d->tex_filter_mask[0] = d->tex_filter_mask[1] = 0;
        for (int s = 0; s < 2; ++s)
            for (uint32_t m = d->active_tex_mask[s]; m; m &= m - 1) {
                const uint32_t i = __builtin_ctz(m);
                if (!d->tex_res[s][i]) continue;
                const uint32_t* t = d->tex[s][i];
                ViewHandle vh;
                if (!native_texture_view(d->tex_obj[s][i], d->tex_res[s][i], t, slot_dim(t), vh)) continue;
                const uint16_t bit = uint16_t(1u << i);
                d->native_tex_ready[s] |= bit;
                d->tex_view[s][i] = vh.id;
                d->tex_dk[s][i] = uint8_t((vh.dim & 3) | ((vh.kind & 3) << 2));
                if (vh.filterable) d->tex_filter_mask[s] |= bit;
            }
        d->material_ready = true;
    }
    // Engine vertex and index buffers already prepared on the GPU: bind them directly. Buffers not
    // prepared yet are uploaded by the pre-pass of the list that records them.
    auto take = [&](unsigned slot, const Draw::Res& r) {
        if (Draw::NativeGeometry g; native_buffer(r, g)) {
            d->native_geo[slot] = g;
            d->native_geo_mask |= 1u << slot;
            d->geo_captured |= 1u << slot;
        }
    };
    if (parts & kMaterialIndex) {
        d->native_geo_mask &= 0xFFFFu, d->geo_captured &= 0xFFFFu;
        if (d->kind == Draw::Indexed) take(16, d->ires);
    }
    if (parts & kMaterialVertices) {
        d->native_geo_mask &= 1u << 16, d->geo_captured &= 1u << 16;
        if (d->inline_vertices.empty())
            for (unsigned slot = 0; slot < 16; ++slot) take(slot, d->vres[slot]);
    }
}

// An engine buffer was bound or moved. A bind of a new resource copies the bytes it describes
// (the engine has finished loading them) and queues the upload; a move of a buffer the renderer
// already owns changes nothing.
void Renderer::native_buffer_event(uint64_t obj, uint64_t res, uint64_t base, uint64_t size, bool index) {
    if (!ntex_on || obj < 0x10000 || !res || base < 0x10000 || !size || size >= (64ull << 20)) return;
    ++nbuf_events;
    const uint32_t id = uint32_t(res >> 32);
    if (Draw::NativeGeometry g; !index && dynamic_at(base, g)) {
        // an engine-written buffer: the GPU reads it where the engine writes it; only its identity is new
        std::unique_lock w(nbuf_mu);
        if (const auto it = dyn.find(obj); it != dyn.end()) it->second.id = id;
        return;
    }
    {
        std::shared_lock r(nbuf_mu);
        const auto it = nbuf.find(obj);
        if (it != nbuf.end() && it->second.id == id && it->second.size == size) { ++nbuf_moves; return; }
    }
    auto bytes = std::make_shared<std::vector<uint8_t>>(size);
    MappingSpans spans;
    if (!guest_capture_read_spans(base, size, spans) || !guest_copy_current_spans(base, size, spans, bytes->data())) {
        ++nbuf_rejected;
        return;
    }
    {
        std::unique_lock w(nbuf_mu);
        NativeBuffer& e = nbuf[obj];
        if (e.id == id && e.size == size) return;  // (another thread got there first)
        if (e.block >= 0) geo_free_later(e.block, e.off, e.size), ++nbuf_retired;
        e = NativeBuffer{id, size, -1, 0, bytes, index ? bytes : nullptr};
        nbuf_gen.fetch_add(1, std::memory_order_release);
    }
    {
        std::lock_guard lk(ntex_qm);
        nbuf_q.emplace_back(obj, id);
    }
    ntex_cv.notify_one();
}

// Upload a buffer's bytes into its own allocation. The loader records the copy in the shared
// upload slot (submitted before any later list); the ordered pre-pass, when a draw needs a buffer
// the loader has not reached yet, records it into the submission it is preparing (into_current),
// ahead of that submission's draws.
bool Renderer::native_buffer_upload(uint64_t obj, uint32_t id, bool into_current) {
    std::shared_ptr<const std::vector<uint8_t>> bytes;
    uint64_t size = 0;
    {
        std::shared_lock r(nbuf_mu);
        const auto it = nbuf.find(obj);
        if (it == nbuf.end() || it->second.id != id) return false;  // released or replaced since
        if (it->second.block >= 0) return true;                      // already uploaded
        bytes = it->second.pending;
        size = it->second.size;
    }
    if (!bytes) return false;
    const uint64_t t0 = now_ns();
    Recorder* const previous = tr;
    struct Restore { Recorder* p; ~Restore() { tr = p; } } restore{previous};
    if (into_current) end_pass();
    else {
        tr = &up_rec;
        if (up_rec.cur == UINT32_MAX) up_rec.submit_no = submit_seq.load(), begin_record();
    }
    if (rc().cur == UINT32_MAX) { ++nbuf_rejected; return false; }
    int block = -1;
    uint64_t off = 0;
    if (!geo_alloc(size, block, off, true)) { ++nbuf_rejected; return false; }
    StagingSpan span;
    Buffer* staging = geometry_staging(size, span);
    if (!staging) { geo_free_now(block, off, size); ++nbuf_rejected; return false; }
    std::memcpy(staging->map + span.offset, bytes->data(), size);
    std::memset(staging->map + span.offset + size, 0, span.size - size);
    VkBufferCopy copy{span.offset, off, span.size};
    vkCmdCopyBuffer(rc().cmd, staging->buf, geo_blocks[size_t(block)].buf.buf, 1, &copy);
    VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    b.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    b.dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT;
    b.dstAccessMask = VK_ACCESS_2_INDEX_READ_BIT | VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT;
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = 1;
    di.pMemoryBarriers = &b;
    vkCmdPipelineBarrier2(rc().cmd, &di);
    bool published = false;
    {
        std::unique_lock w(nbuf_mu);
        const auto it = nbuf.find(obj);
        if (it != nbuf.end() && it->second.id == id && it->second.block < 0) {
            it->second.block = block, it->second.off = off, it->second.pending.reset();
            nbuf_gen.fetch_add(1, std::memory_order_release);
            published = true;
        }
    }
    if (!published) geo_free_later(block, off, size);
    ++nbuf_uploads;
    nbuf_bytes += size;
    nbuf_ns += now_ns() - t0;
    return published;
}

// The native buffer a draw's captured resource names, if it is uploaded.
bool Renderer::native_buffer(const Draw::Res& r, Draw::NativeGeometry& out) {
    if (!r.object || !r.id) return false;
    ++nbuf_lookups;
    if (dynamic_at(r.base, out)) return true;  // (engine-written: read in place)
    std::shared_lock rd(nbuf_mu);
    const auto it = nbuf.find(r.object);
    if (it == nbuf.end()) { ++nbuf_unowned; return false; }
    if (it->second.id != uint32_t(r.id >> 32) || it->second.block < 0) { ++nbuf_unready; return false; }
    out = {uint64_t(geo_blocks[size_t(it->second.block)].buf.buf), it->second.off};
    return true;
}

// An engine buffer object whose resource is gone (released, or now holding another resource)
// no longer owns its allocation.
void Renderer::native_buffer_sweep() {
    if (!opt.res_current) return;
    std::unique_lock w(nbuf_mu);
    for (auto it = nbuf.begin(); it != nbuf.end();) {
        const uint64_t cur = opt.res_current(it->first);
        if (cur && uint32_t(cur >> 32) == it->second.id) { ++it; continue; }
        if (it->second.block >= 0) geo_free_later(it->second.block, it->second.off, it->second.size);
        ++nbuf_retired;
        it = nbuf.erase(it);
        nbuf_gen.fetch_add(1, std::memory_order_release);
    }
    // Engine-written buffers whose resource is gone; one never published (no id) only once it has been
    // unpublished for a whole sweep, so a buffer still being created keeps its memory.
    const uint64_t sweep = nbuf_sweeps.fetch_add(1, std::memory_order_relaxed);
    for (auto it = dyn.begin(); it != dyn.end();) {
        const uint64_t cur = opt.res_current(it->first);
        const bool live = it->second.id ? cur && uint32_t(cur >> 32) == it->second.id : cur || it->second.born + 1 >= sweep;
        if (live) { ++it; continue; }
        geo_free_later(it->second.block, it->second.off, it->second.size);
        ++nbuf_retired;
        it = dyn.erase(it);
    }
}


void Renderer::load_shader(const LoadJob& j) {
    if (j.base < 0x10000) return;
    const bool vs = j.kind == 2;
    const uint8_t* obj = reinterpret_cast<const uint8_t*>(j.base);
    if (!j.res || !opt.res_current || opt.res_current(j.obj) != j.res) { ++ld_stale; return; }
    if (vs) {
        std::lock_guard lk(pipe_m);
        if (opt.res_current(j.obj) != j.res) { ++ld_stale; return; }
        gcn::TexDim dims[16];
        uint8_t kinds[16] = {};
        for (int i = 0; i < 16; ++i) dims[i] = gcn::TexDim::Tex2D;
        Draw dummy{};
        dummy.vs = obj;
        dummy.shader_res[0] = j.res;
        shader(dummy, true, dims, kinds);
    }
    // Pre-build any persisted pipeline specs that use this VS or PS so second runs have 0 misses
    warm_shader_specs(obj, vs, j.res);
}

// ---------------------------------------------------------------------------- lists on engine threads
// A command list recorded on the thread that ended it, into a submission slot of its own. The
// renderer's lock (m) is held for everything that changes shared state - texture uploads and
// target set-up (into the shared upload slot, submitted before any list that follows), pass
// changes, clears, queries, readbacks, and resource-ID resolution - and released for
// plain draw emission. Recorded slots wait for submit_recorded, in the engine's order.
bool Renderer::recording_add(ListRecording& L, Draw* const* items, size_t count) {
    if (!count) return true;
    Recorder& R = L.R;
    Recorder* const prev_tr = tr;
    R.lr = true;
    tr = &R;
    struct Restore { Recorder* p; ~Restore() { tr = p; } } restore{prev_tr};
    const uint64_t t_start = now_ns();
    for (size_t i = 0; i < count; ++i) {
        const Draw* d = items[i];
        if (d->kind == Draw::Indexed || d->kind == Draw::Auto) {
            ++L.draws;
            if (d->pass && std::find(L.passes.begin(), L.passes.end(), d->pass) == L.passes.end()) L.passes.push_back(d->pass);
        }
    }
    std::unique_lock lk(m, std::defer_lock);
    uint64_t waited = 0;
    auto relock = [&] {
        const uint64_t t = now_ns();
        lk.lock();
        waited += now_ns() - t;
    };
    relock();
    struct Account {
        Renderer* g; const uint64_t& t0; const uint64_t& w;
        ~Account() { g->lr_ns += now_ns() - t0, g->lr_wait_ns += w; }
    } account{this, t_start, waited};
    if (R.cur == UINT32_MAX) {  // the list's first segment: its command buffer
        R.submit_no = ++submit_seq;
        ++st.submits;
        retire_completed();
        begin_record();
        while (R.cur == UINT32_MAX) {  // every slot is recorded and waiting for the queue thread
            lk.unlock();
            std::this_thread::yield();
            relock();
            retire_completed();
            begin_record();
        }
        R.dyn.clear();
        R.q_on = false;
        R.pred_cur = -1;
        L.run = Rec{};
        L.run.cmd = R.cmd, L.run.ds = &R.dstate, L.run.parallel = true;  // (one ring chunk stream for the list)
    }
    // uploads and new targets into the shared slot, submitted ahead of every list
    tr = &up_rec;
    up_rec.lr = true;
    up_rec.submit_no = R.submit_no;
    begin_record();
    uint64_t lap0 = now_ns();
    pre_pass(items, count, lk, relock);
    lr_phase[0] += now_ns() - lap0;
    tr = &R;
    bool queries = false;
    for (size_t i = 0; i < count; ++i) queries |= items[i]->kind == Draw::ZPass;
    if (queries && !L.queries_reset) {  // (once per command buffer, outside a render pass)
        Sub& sb = subs[R.cur];
        if (!sb.qpool) {
            VkQueryPoolCreateInfo qci{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            qci.queryType = VK_QUERY_TYPE_OCCLUSION;
            qci.queryCount = kQueries;
            vkCreateQueryPool(ctx.device, &qci, nullptr, &sb.qpool);
        }
        if (sb.qpool) {
            end_pass();
            vkCmdResetQueryPool(R.cmd, sb.qpool, 0, kQueries);
            R.q_on = true;
        }
        L.queries_reset = true;
    }
    Rec& run_rec = L.run;
    for (size_t i = 0; i < count; ++i) {
        Draw* d = items[i];
        if (d->kind != Draw::Indexed && d->kind != Draw::Auto) L.pass_open = false;
        // Items with GPU work make the next sync point's barrier needed (the CPU-side items, applied at
        // submission, and the predicate's end record none).
        if (d->kind != Draw::Sync && d->kind != Draw::Dma && d->kind != Draw::Eop && d->kind != Draw::WriteData &&
            d->kind != Draw::PredOff)
            R.since_barrier = true;
        if (d->kind == Draw::Clear || d->kind == Draw::CopyTarget || d->kind == Draw::PredOn) R.outside_work = true;
        switch (d->kind) {
        case Draw::Clear: clear(*d); break;
        case Draw::CopyTarget: copy_target(*d); break;
        case Draw::Sync:  // (the engine's own sync point)
            if (d->sync_mask) { flush_targets(*d); ++target_flushes; break; }
            ++syncs;
            // A sync point with no GPU work since the last full barrier orders nothing new: the engine
            // often waits again on what it has just waited for (a flush followed by a resolve's wait).
            if (!R.since_barrier) { ++syncs_coalesced; break; }
            // Inside a pass with only draws since the last full barrier, the writes to order are this
            // pass's attachment writes (graphics shaders translate no memory stores): the pass's end
            // makes them visible to every later read (attachment_barrier), and a draw of this pass that
            // samples its own attachment reads a snapshot. Ending the pass here would store and load
            // its attachments and drain the GPU for nothing.
            if (R.in_pass && !R.outside_work) { R.full_due = true, ++syncs_at_pass_end; break; }
            end_pass();
            barrier();
            break;
        case Draw::ZPass: if (R.q_on) zpass(d->index_addr); break;
        case Draw::PredOn: predicate(d->index_addr, d->count & 1); break;
        case Draw::PredOff: R.pred_cur = -1; break;
        case Draw::Dma: break;  // (applied at the list's submission: apply_memory_writes)
        case Draw::Eop:
        case Draw::WriteData: break;  // (CPU-visible: done at submission)
        default: {
            // a run of plain draws into the same targets: recorded without the lock
            size_t j = i + 1;
            auto plain = [&](const Draw* x) {
                return (x->kind == Draw::Indexed || x->kind == Draw::Auto) && std::memcmp(x->color, d->color, sizeof d->color) == 0 &&
                       std::memcmp(x->depth, d->depth, sizeof d->depth) == 0;
            };
            while (j < count && plain(items[j])) ++j;
            uint64_t lap = now_ns();
            Image* colors[8] = {};
            for (int k = 0; k < 5; ++k) colors[k] = color_target(d->color[k]);
            Image* depth = depth_target(d->depth);
            lr_phase[1] += now_ns() - lap, lap = now_ns();
            if (!depth && std::none_of(colors, colors + 8, [](Image* x) { return x != nullptr; })) {
                for (size_t k = i; k < j; ++k) skip("no target");
                i = j - 1;
                break;
            }
            // Every target a draw samples was made readable by an engine flush, unless it is one of the
            // run's own attachments (a snapshot). One that was not is a blocker: logged and counted.
            if (!R.unflushed.empty())
                for (size_t k = i; k < j; ++k) {
                    const Draw* x = items[k];
                    if (!x->samples_target) continue;
                    for (int s2 = 0; s2 < kStages; ++s2)
                        for (uint32_t m = x->active_tex_mask[s2]; m; m &= m - 1) {
                            const uintptr_t rt = x->tex_target[s2][__builtin_ctz(m)];
                            Image* t = reinterpret_cast<Image*>(rt & ~uintptr_t(2));
                            if (!t || t == depth || std::find(colors, colors + 8, t) != colors + 8) continue;
                            if (std::find(R.unflushed.begin(), R.unflushed.end(), t) == R.unflushed.end()) continue;
                            ++unflushed_samples;
                            static std::atomic<int> told{0};
                            if (told++ < 16)
                                log("native renderer: BLOCKER: a draw (caller %llx) samples target %llx %ux%u, rendered in this "
                                    "command buffer with no engine flush since", (unsigned long long)x->caller,
                                    (unsigned long long)t->base, t->w, t->h);
                        }
                }
            // A run that samples no attached target needs no snapshot, and only this list's own pass
            // state changes: decided without the lock from this thread's target lookups.
            lk.unlock();
            if (!feedback_snapshots(items + i, j - i, colors, depth, false, true)) {
                relock();
                feedback_snapshots(items + i, j - i, colors, depth);
                ++lr_fb_locked;
                lk.unlock();
            }
            lr_phase[2] += now_ns() - lap, lap = now_ns();
            ++lr_runs;
            resolve_draw_resources(items + i, j - i, &lk);
            if (!lk.owns_lock()) relock();
            lr_phase[3] += now_ns() - lap, lap = now_ns();
            begin_pass(colors, depth);
            lr_phase[4] += now_ns() - lap;
            // The adjacent PSO fast path and the attachment formats are valid only inside this run.
            run_rec.last_pipeline_draw=false;
            run_rec.last_pipeline=nullptr;
            run_rec.target_signature_valid=false;
            L.pass_open = true, L.pass_key = R.pass_key, L.depth = depth;
            std::memcpy(L.colors, colors, sizeof L.colors);
            std::memcpy(L.color_regs, d->color, sizeof L.color_regs);
            std::memcpy(L.depth_regs, d->depth, sizeof L.depth_regs);
            lk.unlock();
            lap = now_ns();
            for (size_t k = i; k < j; ++k) draw(*items[k], run_rec, colors, depth);
            lr_phase[5] += now_ns() - lap;
            relock();
            i = j - 1;
            break;
        }
        }
    }
    return true;
}

// A draw recorded at its call, into the list's open render pass when its targets are the ones the
// pass was opened for and nothing it reads needs the lock: a self-contained draw (draw_self_contained:
// engine textures and buffers only), or one that also samples render targets this thread has already
// resolved, none of them an attachment of the pass (no feedback copy) and none a depth target's
// stencil. Otherwise a self-contained draw goes through recording_add, which opens the pass for later
// draws; any other draw is refused (false) and waits for the list's next run.
bool Renderer::recording_draw(ListRecording& L, Draw* d, bool self_contained) {
    Recorder& R = L.R;
    // (pass_live: something in the open pass reads an attachment in place; a later write to it must
    // split the pass, which the run loop decides)
    const bool open = L.pass_open && R.cur != UINT32_MAX && R.in_pass && R.pass_key == L.pass_key && R.pass_live.empty() &&
                      std::memcmp(d->color, L.color_regs, sizeof L.color_regs) == 0 &&
                      std::memcmp(d->depth, L.depth_regs, sizeof L.depth_regs) == 0;
    if (!open) {
        if (!self_contained) return false;
        recording_add(L, &d, 1);
        ++lr_slow_draws;
        return true;
    }
    if (!self_contained) {
        if (!R.snaps.empty()) return false;
        for (int s = 0; s < 2; ++s)
            for (uint32_t m = d->active_tex_mask[s] & ~d->native_tex_ready[s]; m; m &= m - 1) {
                const uint32_t slot = __builtin_ctz(m);
                if (d->tex_res[s][slot]) return false;  // (an engine texture without a native view yet)
                Image *ri = nullptr, *sti = nullptr;
                if (!sampled_target(d->tex[s][slot], d->tex_target[s][slot], false, ri, sti) || !ri || sti || ri == L.depth) return false;
                for (Image* c : L.colors)
                    if (c == ri) return false;
            }
    }
    const uint64_t t0 = now_ns();
    Recorder* const prev_tr = tr;
    tr = &R;
    bool refused = false;
    resolve_draw_resources(&d, 1, nullptr, &refused);
    if (refused) {
        tr = prev_tr;
        ++lr_refused_draws;
        return false;
    }
    d->native_geo_mask = d->geo_captured;
    ++L.draws;
    if (d->pass && (L.passes.empty() || L.passes.back() != d->pass) &&
        std::find(L.passes.begin(), L.passes.end(), d->pass) == L.passes.end())
        L.passes.push_back(d->pass);
    draw(*d, L.run, L.colors, L.depth);
    tr = prev_tr;
    ++(self_contained ? lr_fast_draws : lr_target_draws);
    const uint64_t t = now_ns() - t0;
    lr_phase[5] += t, lr_ns += t;
    return true;
}

bool Renderer::recording_end(ListRecording& L, uint32_t& handle) {
    Recorder& R = L.R;
    if (R.cur == UINT32_MAX) return false;  // (nothing was recorded)
    Recorder* const prev_tr = tr;
    tr = &R;
    struct Restore { Recorder* p; ~Restore() { tr = p; } } restore{prev_tr};
    const uint64_t t_start = now_ns();
    // The command buffer and its submission slot belong to this list (subs never moves): it is finished
    // here, on the engine's thread, without the renderer lock. Only the query predicates (shared slots)
    // and the statistics and the slot's state, which the submitting thread reads, take it.
    end_pass();
    R.pred_cur = -1;
    if (R.q_on) {
        std::lock_guard lk(m);
        store_query_predicates();
    }
    R.q_on = false;
    flush_uploads();
    if (subs[R.cur].timepool)
        vkCmdWriteTimestamp2(R.cmd, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, subs[R.cur].timepool, 1);
    vkEndCommandBuffer(R.cmd);
    std::lock_guard lk(m);
    if (!L.passes.empty()) {
        std::lock_guard pl(pass_stats_m);
        for (uint64_t p : L.passes) ++pass_lists[p];
        pass_draws += L.draws;
    }
    par_draws += L.run.draws;
    ++par_runs;
    merge(L.run);
    subs[R.cur].state = Sub::Recorded;
    subs[R.cur].dyn = std::move(R.dyn);
    R.dyn.clear();
    handle = R.cur;
    R.cur = UINT32_MAX, R.cmd = VK_NULL_HANDLE;
    const uint64_t t = now_ns() - t_start;
    lr_phase[6] += t, lr_ns += t;
    ++lr_lists;
    return true;
}

// A list abandoned before its end (the engine began another on the context): its command buffer is
// ended and its slot returned without being submitted.
void Renderer::recording_abort(ListRecording& L) {
    uint32_t h;
    if (!recording_end(L, h)) return;
    std::lock_guard lk(m);
    discard_recorded(h);
}

// The recorded lists of one submission, after the shared upload slot.
void Renderer::submit_recorded(const std::vector<uint32_t>& handles) {
    const uint64_t t0 = now_ns();
    struct Account { Renderer* g; uint64_t t0; ~Account() { g->lr_sub_ns += now_ns() - t0; } } account{this, t0};
    // CPU-written textures the lists sample, as they are now (the console's GPU reads them when
    // it runs the list, after this): rewritten since the list ended -> copied again, in place,
    // in the upload slot that goes first
    for (uint32_t h : handles) {
        if (h >= subs.size()) continue;
        for (const auto& u : subs[h].dyn) {
            const auto ts = fmt::decode_tsharp(u.t);
            auto it = textures.find(tex_key(u.t, 0));
            if (it == textures.end() || !it->second || !it->second->src_size || guest_region_extent(ts.base) < it->second->src_size) continue;
            Image* img = it->second.get();
            if (img->content != u.hash) continue;  // (copied again since: done)
            if (hash_bytes(reinterpret_cast<const void*>(ts.base), img->src_size) == u.hash) continue;
            ++dyn_late;
            Recorder* const prev_tr = tr;
            tr = &up_rec;
            up_rec.lr = true;
            if (up_rec.cur == UINT32_MAX) up_rec.submit_no = submit_seq.load(), begin_record();
            if (up_rec.cur != UINT32_MAX) {
                img->stale = true;
                upload_texture(u.t);
            }
            tr = prev_tr;
        }
        subs[h].dyn.clear();
    }
    if (up_rec.cur != UINT32_MAX) {
        Recorder* const prev_tr = tr;
        tr = &up_rec;
        submit();
        tr = prev_tr;
    }
    // Preserve logical per-list serials and completion results while
    // avoiding one host/driver crossing for each already-recorded list.
    std::array<uint32_t,32> group;
    size_t n=0;
    static const bool group_on=[]{
        const char* v=std::getenv("D1_NG_GROUP_SUBMIT");return !v||std::atoi(v)!=0;
    }();
    for(uint32_t h:handles){
        if(h>=subs.size()||subs[h].state!=Sub::Recorded)continue;
        if(!group_on){submit_sub(h);continue;}
        if(std::find(group.begin(),group.begin()+n,h)!=group.begin()+n)continue;
        group[n++]=h;
        if(n==group.size()){submit_recorded_group(group.data(),n);n=0;}
    }
    submit_recorded_group(group.data(),n);
    retire_completed();
}

void Renderer::discard_recorded(uint32_t h) {
    if (h >= subs.size() || subs[h].state != Sub::Recorded) return;
    Sub& sb = subs[h];
    sb.zrecs.clear(), sb.q_used = 0;
    for (auto& b : sb.staging) free_buffer(b);
    sb.staging.clear();
    for (auto& b : sb.geo_staging) free_buffer(b);
    sb.geo_staging.clear();
    sb.geo_staging_used = sb.geo_staging_committed = 0;
    if (lt_on) { std::lock_guard l(lt_m); sb.lt_refs.clear(); }
    sb.state = Sub::Idle;
    idle_subs.push_back(h);
    reap();
}

// False when the CPU has written a small render target's memory since the GPU rendered it:
// the game reuses the memory for data it writes itself (the 32x32 light tables at
// 0x579214000.. are rendered to some frames and written by the CPU in others), so the T# must
// read the memory again. The address stops counting as a render target until it is rendered.
bool Renderer::target_current(uint64_t base) {
    auto it = target_by_base.find(base);
    if (it == target_by_base.end()) return true;
    Image* img = it->second;
    if (img->depth || img->tv_version == ~0ull || mem_version(base, img->tv_size) == img->tv_version)
        return true;
    target_by_base.erase(it);
    ++target_views_gen;
    (++targets_gen, ++gen_why[4]);
    target_bases.erase(base);
    img->tv_version = ~0ull, img->tv_frame = 0;
    ++st.target_writes;
    return false;
}

// ---------------------------------------------------------------------------- occlusion
// The game counts samples that pass the depth test with ZPASS_DONE dumps (8 DB counters,
// 16 bytes apart: begin at +0, end at +8 of a query's results) and either reads the counts or
// predicates draws on them (SET_PREDICATION: lens flares and light halos behind walls). One
// Vulkan occlusion query counts each stretch of draws between two dumps; at a dump the
// counter is the sum of the stretches so far. Predicates for conditional rendering are copied
// from the query between a begin and an end dump into a slot per query address.
void Renderer::q_begin() {
    if (!rc().q_on || rc().q_active >= 0 || !rc().in_pass) return;
    Sub& sb = subs[rc().cur];
    if (sb.q_used >= kQueries) return;
    vkCmdBeginQuery(rc().cmd, sb.qpool, sb.q_used, ctx.occlusion_precise ? VK_QUERY_CONTROL_PRECISE_BIT : 0);
    rc().q_active = int32_t(sb.q_used++);
}

void Renderer::q_end() {
    if (rc().q_active < 0) return;
    vkCmdEndQuery(rc().cmd, subs[rc().cur].qpool, uint32_t(rc().q_active));
    rc().q_active = -1;
}

void Renderer::zpass(uint64_t dest) {
    if (!rc().q_on) return;
    Sub& sb = subs[rc().cur];
    uint32_t boundary;
    if (rc().q_active >= 0) {
        q_end();
        boundary = sb.q_used;
        q_begin();
    } else {
        boundary = sb.q_used;
    }
    sb.zrecs.push_back({dest, boundary, guest_mapping_identity(dest, 7 * 16 + 8)});
    ++st.zpass_dumps;
}

uint32_t Renderer::pred_slot(uint64_t base, uint64_t mapping) {
    auto it = pred_slots.find(base);
    if (it != pred_slots.end()) {
        it->second.mapping = mapping;
        return it->second.slot;
    }
    if (pred_slots.size() >= kPredSlots) pred_slots.clear();  // (reused from the start)
    const uint32_t slot = uint32_t(pred_slots.size());
    pred_slots[base] = {slot, mapping};
    return slot;
}

bool Renderer::init_pred_reduce() {
    if (pred_reduce) return true;
    if (pred_reduce_failed) return false;
    pred_reduce_failed = true;
    auto fail = [&]() {
        if (pred_pool) vkDestroyDescriptorPool(ctx.device, pred_pool, nullptr);
        if (pred_layout) vkDestroyPipelineLayout(ctx.device, pred_layout, nullptr);
        if (pred_set_layout) vkDestroyDescriptorSetLayout(ctx.device, pred_set_layout, nullptr);
        pred_pool = VK_NULL_HANDLE;
        pred_layout = VK_NULL_HANDLE;
        pred_set_layout = VK_NULL_HANDLE;
        pred_set = VK_NULL_HANDLE;
        if (pred_scratch.buf) free_buffer(pred_scratch);
        log("native renderer: occlusion reduction initialization failed; multi-pass predicate unavailable");
        return false;
    };
    pred_scratch = make_buffer(uint64_t(kQueries) * 8,
        VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false);
    if (!pred_scratch.buf) return fail();
    VkDescriptorSetLayoutBinding bindings[2] = {
        {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}
    };
    VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    sl.bindingCount = 2; sl.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(ctx.device, &sl, nullptr, &pred_set_layout) != VK_SUCCESS) return fail();
    VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, 12};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1; pl.pSetLayouts = &pred_set_layout;
    pl.pushConstantRangeCount = 1; pl.pPushConstantRanges = &range;
    if (vkCreatePipelineLayout(ctx.device, &pl, nullptr, &pred_layout) != VK_SUCCESS) return fail();
    VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2};
    VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.maxSets = 1; pool.poolSizeCount = 1; pool.pPoolSizes = &size;
    if (vkCreateDescriptorPool(ctx.device, &pool, nullptr, &pred_pool) != VK_SUCCESS) return fail();
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = pred_pool; ai.descriptorSetCount = 1; ai.pSetLayouts = &pred_set_layout;
    if (vkAllocateDescriptorSets(ctx.device, &ai, &pred_set) != VK_SUCCESS) return fail();
    const VkDescriptorBufferInfo infos[2] = {
        {pred_scratch.buf, 0, pred_scratch.size}, {pred_buf.buf, 0, pred_buf.size}
    };
    VkWriteDescriptorSet writes[2]{};
    for (uint32_t i = 0; i < 2; ++i) {
        writes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        writes[i].dstSet = pred_set; writes[i].dstBinding = i;
        writes[i].descriptorCount = 1; writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[i].pBufferInfo = &infos[i];
    }
    vkUpdateDescriptorSets(ctx.device, 2, writes, 0, nullptr);
    const auto code = query_reduce_shader();
    VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    mi.codeSize = code.size() * sizeof(uint32_t); mi.pCode = code.data();
    VkShaderModule shader = VK_NULL_HANDLE;
    if (vkCreateShaderModule(ctx.device, &mi, nullptr, &shader) != VK_SUCCESS) return fail();
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT; ci.stage.module = shader; ci.stage.pName = "main";
    ci.layout = pred_layout;
    const VkResult result = vkCreateComputePipelines(ctx.device, VK_NULL_HANDLE, 1, &ci, nullptr, &pred_reduce);
    vkDestroyShaderModule(ctx.device, shader, nullptr);
    if (result != VK_SUCCESS) {
        if (pred_reduce) vkDestroyPipeline(ctx.device, pred_reduce, nullptr);
        pred_reduce = VK_NULL_HANDLE;
        return fail();
    }
    pred_reduce_failed = false;
    return true;
}

bool Renderer::write_predicate(uint32_t slot, uint32_t first, uint32_t end, bool prepared) {
    Sub& sb = subs[rc().cur];
    if (first > end || end > sb.q_used) return false;
    if (!prepared) barrier(); // any prior conditional read must finish before slot reuse
    if (first == end) {
        vkCmdFillBuffer(rc().cmd, pred_buf.buf, uint64_t(slot) * 4, 4, 0);
    } else {
        if (!sb.qpool || !init_pred_reduce()) return false;
        // Order scratch reuse and any preceding conditional reads. All work
        // remains on the Vulkan queue; the CPU never waits for query values.
        if (!prepared) {
            vkCmdCopyQueryPoolResults(rc().cmd, sb.qpool, first, end - first,
                pred_scratch.buf, 0, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
            barrier();
        }
        const uint32_t constants[3] = {end - first, slot, prepared ? first : 0};
        vkCmdBindPipeline(rc().cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pred_reduce);
        vkCmdBindDescriptorSets(rc().cmd, VK_PIPELINE_BIND_POINT_COMPUTE,
            pred_layout, 0, 1, &pred_set, 0, nullptr);
        vkCmdPushConstants(rc().cmd, pred_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof constants, constants);
        vkCmdDispatch(rc().cmd, 1, 1, 1);
    }
    if (!prepared) barrier();
    return true;
}

// Copies the predicate for the query at `base` (begin and end dumped in this submission) into
// its slot: zero when no draws ran, otherwise the OR of actual 64-bit query counts.
static bool query_span(const std::vector<Sub::ZRec>& zr, uint64_t base, uint32_t& b0, uint32_t& b1, uint64_t mapping = 0) {
    for (size_t i = zr.size(); i-- > 0;)
        if (zr[i].dest == base + 8 && (!mapping || zr[i].mapping == mapping)) {
            for (size_t j = i; j-- > 0;)
                if (zr[j].dest == base && zr[j].mapping == zr[i].mapping && zr[j].mapping) {
                    b0 = zr[j].boundary, b1 = zr[i].boundary;
                    return true;
                }
            return false;
        }
    return false;
}

void Renderer::predicate(uint64_t base, bool draw_if_visible) {
    rc().pred_cur = -1;
    if (!ctx.conditional_rendering) return;
    if (!pred_buf.buf) {
        pred_buf = make_buffer(kPredSlots * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_CONDITIONAL_RENDERING_BIT_EXT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false);
        if (!pred_buf.buf) return;
    }
    Sub& sb = subs[rc().cur];
    uint32_t b0 = 0, b1 = 0;
    const uint64_t mapping = guest_mapping_identity(base, 8 * 16);
    if (!mapping) return;
    if (rc().q_on && query_span(sb.zrecs, base, b0, b1, mapping)) {
        const uint32_t slot = pred_slot(base, mapping);
        end_pass();  // (copies and compute run outside rendering)
        if (!write_predicate(slot, b0, b1)) {
            pred_slots[base].mapping = 0; // retain slot ownership even when unavailable
            return;
        }
        rc().pred_cur = int32_t(slot);
    } else if (auto it = pred_slots.find(base); it != pred_slots.end() && it->second.mapping == mapping) {
        rc().pred_cur = int32_t(it->second.slot);  // from an earlier submission
    } else {
        return;  // never counted: draw
    }
    rc().pred_invert = !draw_if_visible;
    static const bool log_q = std::getenv("D1_NG_LOG_QUERIES") != nullptr;
    static int n = 0;
    if (log_q && n++ < 400) log("ng predicate %llx: draw if %s", (unsigned long long)base, draw_if_visible ? "visible" : "hidden");
}

// At the end of a submission: predicates of the queries it completed, for later submissions.
void Renderer::store_query_predicates() {
    if (!ctx.conditional_rendering) return;
    Sub& sb = subs[rc().cur];
    if (!pred_buf.buf)
        pred_buf = make_buffer(kPredSlots * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_CONDITIONAL_RENDERING_BIT_EXT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false);
    if (!pred_buf.buf) return;
    struct Job { uint64_t base, mapping; uint32_t first, end; };
    std::vector<Job> jobs;
    std::unordered_set<uint64_t> stored;
    for (const auto& z : sb.zrecs) {
        if ((z.dest & 15) != 0) continue;
        uint32_t b0, b1;
        const uint64_t mapping = guest_mapping_identity(z.dest, 8 * 16);
        if (!mapping || mapping != z.mapping || !stored.insert(z.dest).second ||
            !query_span(sb.zrecs, z.dest, b0, b1, mapping)) continue;
        if (b0 <= b1 && b1 <= sb.q_used) jobs.push_back({z.dest, mapping, b0, b1});
    }
    if (jobs.empty()) return;
    // Copy a query pool once, then write disjoint slots with no inter-job
    // barriers. Fall back to individually ordered writes if slot allocation
    // could wrap and reuse a slot within this batch.
    const bool has_counts = std::any_of(jobs.begin(), jobs.end(),
        [](const Job& j) { return j.first != j.end; });
    const bool batch = !rc().lr && pred_slots.size() + jobs.size() <= kPredSlots &&
        (!has_counts || (sb.qpool && init_pred_reduce()));
    if (batch) {
        barrier();
        if (has_counts) {
            vkCmdCopyQueryPoolResults(rc().cmd, sb.qpool, 0, sb.q_used, pred_scratch.buf,
                0, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
            barrier();
        }
    }
    for (const auto& j : jobs) {
        const uint32_t slot = pred_slot(j.base, j.mapping);
        if (!write_predicate(slot, j.first, j.end, batch)) pred_slots[j.base].mapping = 0;
    }
    if (batch) barrier();
}

// When the submission is done: every dump's counter into guest memory (DB 0 carries the count,
// DBs 1-7 zero; bit 63: valid), where the game reads them.
void Renderer::write_zpass_results(Sub& sb) {
    if (sb.zrecs.empty() && !sb.q_used) return;
    std::vector<uint64_t> res(sb.q_used, 0);
    if (sb.q_used) {
        // write_results runs only after the submission completed. WAIT here
        // would hide a missing query end and could deadlock the completion thread.
        const VkResult result = vkGetQueryPoolResults(ctx.device, sb.qpool, 0, sb.q_used,
            res.size() * 8, res.data(), 8, VK_QUERY_RESULT_64_BIT);
        if (result != VK_SUCCESS) {
            log("native renderer: completed submission has unavailable occlusion results (%d, %u queries)",
                int(result), sb.q_used);
            std::_Exit(1);
        }
    }
    std::vector<uint64_t> prefix(sb.q_used + 1, 0);
    for (uint32_t i = 0; i < sb.q_used; ++i) prefix[i + 1] = prefix[i] + res[i];
    for (const auto& z : sb.zrecs) {
        uint64_t v = (zcount_base + prefix[std::min<uint32_t>(z.boundary, sb.q_used)]) & 0x7FFFFFFFFFFFFFFFull;
        if (!guest_write_current_mapping(z.dest, 7 * 16 + 8, z.mapping,
                [](void* dest, void* opaque) {
                    auto* r = static_cast<volatile uint64_t*>(dest);
                    const uint64_t value = *static_cast<const uint64_t*>(opaque);
                    for (int k = 0; k < 8; ++k) r[k * 2] = (k == 0 ? value : 0) | 0x8000000000000000ull;
                }, &v))
            ++expired_gpu_results;
    }
    // D1_NG_LOG_QUERIES: (diagnostics) each query's sample count
    static const bool log_q = std::getenv("D1_NG_LOG_QUERIES") != nullptr;
    if (log_q) {
        static int n = 0;
        for (const auto& z : sb.zrecs) {
            uint32_t b0, b1;
            if ((z.dest & 15) || !query_span(sb.zrecs, z.dest, b0, b1) || n >= 400) continue;
            ++n;
            log("ng query %llx: %llu samples (%u stretches)", (unsigned long long)z.dest,
                (unsigned long long)(prefix[std::min(b1, sb.q_used)] - prefix[std::min(b0, sb.q_used)]), b1 - b0);
        }
    }
    zcount_base += prefix[sb.q_used];
    sb.q_used = 0;
    sb.zrecs.clear();
}

// ---------------------------------------------------------------------------- presentation
bool Renderer::make_swapchain(uint32_t w, uint32_t h) {
    if (!sc.surface) {
        WindowHandles wh;
        if (!opt.window_handles || !opt.window_handles(wh) ||
            !create_surface(ctx, wh.type == WindowHandles::kWin32 ? WindowSystem::Win32 : WindowSystem::Xlib, wh.display,
                            wh.window, &sc.surface)) {
            log("native renderer: could not create a window surface; not presenting");
            sc.failed = true;
            return false;
        }
        VkBool32 ok = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(ctx.gpu, ctx.queue_family, sc.surface, &ok);
        if (!ok || !vkCreateSwapchainKHR) {
            log("native renderer: %s cannot present to this window", ctx.name);
            sc.failed = true;
            return false;
        }
        // format: 8-bit UNORM (the video-out bytes are already sRGB-encoded; no conversion)
        uint32_t n = 0;
        vkGetPhysicalDeviceSurfaceFormatsKHR(ctx.gpu, sc.surface, &n, nullptr);
        std::vector<VkSurfaceFormatKHR> fmts(n);
        vkGetPhysicalDeviceSurfaceFormatsKHR(ctx.gpu, sc.surface, &n, fmts.data());
        sc.format = fmts.empty() ? VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR} : fmts[0];
        for (auto& f : fmts)
            if ((f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) &&
                f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                sc.format = f;
                break;
            }
        // present mode: the requested one if offered, else FIFO (always available)
        vkGetPhysicalDeviceSurfacePresentModesKHR(ctx.gpu, sc.surface, &n, nullptr);
        std::vector<VkPresentModeKHR> modes(n);
        vkGetPhysicalDeviceSurfacePresentModesKHR(ctx.gpu, sc.surface, &n, modes.data());
        const std::string want = opt.present_mode ? opt.present_mode : "Fifo";
        const VkPresentModeKHR wm = want == "Immediate" ? VK_PRESENT_MODE_IMMEDIATE_KHR
                                  : want == "Mailbox"   ? VK_PRESENT_MODE_MAILBOX_KHR
                                                        : VK_PRESENT_MODE_FIFO_KHR;
        sc.mode = VK_PRESENT_MODE_FIFO_KHR;
        for (auto m : modes)
            if (m == wm) sc.mode = wm;
        if (sc.mode != wm && wm == VK_PRESENT_MODE_IMMEDIATE_KHR)  // no tearing mode: the next least latency
            for (auto m : modes)
                if (m == VK_PRESENT_MODE_MAILBOX_KHR) sc.mode = m;
        log("native renderer: presenting %s (%s), format %d", sc.mode == VK_PRESENT_MODE_IMMEDIATE_KHR ? "Immediate"
                                                              : sc.mode == VK_PRESENT_MODE_MAILBOX_KHR ? "Mailbox"
                                                                                                       : "Fifo",
            want.c_str(), int(sc.format.format));
    }
    VkSurfaceCapabilitiesKHR caps{};
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(ctx.gpu, sc.surface, &caps);
    VkExtent2D ext{w, h};
    if (caps.currentExtent.width != UINT32_MAX) ext = caps.currentExtent;
    ext.width = std::clamp(ext.width, caps.minImageExtent.width, std::max(caps.minImageExtent.width, caps.maxImageExtent.width));
    ext.height = std::clamp(ext.height, caps.minImageExtent.height, std::max(caps.minImageExtent.height, caps.maxImageExtent.height));
    if (!ext.width || !ext.height) return false;  // minimised
    uint32_t count = std::max(caps.minImageCount, sc.mode == VK_PRESENT_MODE_MAILBOX_KHR ? 3u : 2u);
    if (caps.maxImageCount) count = std::min(count, caps.maxImageCount);
    VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    ci.surface = sc.surface;
    ci.minImageCount = count;
    ci.imageFormat = sc.format.format;
    ci.imageColorSpace = sc.format.colorSpace;
    ci.imageExtent = ext;
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                                                                                         : caps.currentTransform;
    ci.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
                            ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                            : VkCompositeAlphaFlagBitsKHR(caps.supportedCompositeAlpha & -caps.supportedCompositeAlpha);
    ci.presentMode = sc.mode;
    ci.clipped = VK_TRUE;
    ci.oldSwapchain = sc.chain;
    VkSwapchainKHR chain = VK_NULL_HANDLE;
    const VkResult r = vkCreateSwapchainKHR(ctx.device, &ci, nullptr, &chain);
    destroy_swapchain(true);
    if (r != VK_SUCCESS) {
        log("native renderer: vkCreateSwapchainKHR failed (%d)", int(r));
        return false;
    }
    sc.chain = chain;
    sc.extent = ext;
    uint32_t n = 0;
    vkGetSwapchainImagesKHR(ctx.device, chain, &n, nullptr);
    sc.images.resize(n);
    vkGetSwapchainImagesKHR(ctx.device, chain, &n, sc.images.data());
    VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    sc.ready.resize(n);
    for (auto& x : sc.ready) vkCreateSemaphore(ctx.device, &si, nullptr, &x);
    sc.acquired.resize(opt.frames_in_flight + 2);
    sc.acquire_serial.assign(sc.acquired.size(), 0);
    sc.slot = 0;
    for (auto& x : sc.acquired) vkCreateSemaphore(ctx.device, &si, nullptr, &x);
    sc.want_w = w, sc.want_h = h, sc.stale = false;
    log("native renderer: swapchain %ux%u, %u images", ext.width, ext.height, n);
    return true;
}

void Renderer::destroy_swapchain(bool keep_surface) {
    if (sc.chain || !sc.acquired.empty()) wait_idle(), vkDeviceWaitIdle(ctx.device);
    for (auto x : sc.ready) vkDestroySemaphore(ctx.device, x, nullptr);
    for (auto x : sc.acquired) vkDestroySemaphore(ctx.device, x, nullptr);
    sc.ready.clear(), sc.acquired.clear(), sc.acquire_serial.clear(), sc.images.clear();
    sc.slot = 0;
    if (sc.chain) vkDestroySwapchainKHR(ctx.device, sc.chain, nullptr);
    sc.chain = VK_NULL_HANDLE;
    if (!keep_surface && sc.surface) vkDestroySurfaceKHR(ctx.instance, sc.surface, nullptr), sc.surface = VK_NULL_HANDLE;
}

VkFormat unorm_of(VkFormat f) {
    switch (f) {
    case VK_FORMAT_R8G8B8A8_SRGB: return VK_FORMAT_R8G8B8A8_UNORM;
    case VK_FORMAT_B8G8R8A8_SRGB: return VK_FORMAT_B8G8R8A8_UNORM;
    case VK_FORMAT_A8B8G8R8_SRGB_PACK32: return VK_FORMAT_A8B8G8R8_UNORM_PACK32;
    default: return VK_FORMAT_UNDEFINED;
    }
}

// Blit the flipped video-out image into the window, letterboxed to keep its aspect ratio.
void Renderer::present(uint64_t addr) {
    if (sc.failed || !opt.window_size) return;
    Image** disp = display_target(addr);
    if (!disp || !*disp) return;
    Image* src = *disp;
    uint32_t ww = 0, wh = 0;
    opt.window_size(ww, wh);
    if (!ww || !wh) return;  // minimised
    if (!sc.chain || sc.stale || ww != sc.want_w || wh != sc.want_h)
        if (!make_swapchain(ww, wh)) return;
    const uint32_t slot = sc.slot;
    // Binary acquire semaphores cannot be reused while a previous GPU wait is
    // pending. Track actual submission completion rather than assuming cycling
    // through N frame slots is sufficient.
    if (sc.acquire_serial[slot] > serial_done) wait_serial(sc.acquire_serial[slot]);
    // Reserve a command buffer before acquiring an image. If every slot is
    // recorded but not submitted yet, don't acquire an image we cannot release.
    begin_record();
    if (rc().cur == UINT32_MAX) return;
    uint32_t index = 0;
    // (the swapchain and the queue are only used on this thread: the lock is released while
    // presentation may block, so the engine's threads keep recording)
    const uint64_t acquire_begin = now_ns();
    m.unlock();
    VkResult r = vkAcquireNextImageKHR(ctx.device, sc.chain, UINT64_MAX, sc.acquired[slot], VK_NULL_HANDLE, &index);
    const uint64_t acquire_ns = now_ns() - acquire_begin;
    m.lock();
    st.t_acquire += acquire_ns;
    st.max_acquire = std::max(st.max_acquire, acquire_ns);
    if (r == VK_ERROR_OUT_OF_DATE_KHR) {
        submit();
        sc.stale = true;
        return;
    }
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) {
        static int logged = 0;
        if (logged++ < 5) log("native renderer: vkAcquireNextImageKHR failed (%d)", int(r));
        submit();
        if (r == VK_ERROR_SURFACE_LOST_KHR) destroy_swapchain(false);
        return;
    }
    sc.slot = (slot + 1) % uint32_t(sc.acquired.size());
    end_pass();
    order_attachments(&src, 1);  // (what rendered it, before the copy or blit reads it)
    // sRGB-format sources: copy the bytes into a UNORM image first (a blit would decode them)
    Image* from = src;
    if (const VkFormat uf = unorm_of(src->format); uf != VK_FORMAT_UNDEFINED) {
        if (!sc.raw || sc.raw->w != src->w || sc.raw->h != src->h || sc.raw->format != uf) {
            bury(std::move(sc.raw));
            sc.raw = make_image(uf, src->w, src->h, 1, 1, 1, false, false, false, false);
        }
        if (sc.raw) {
            VkImageCopy c{};
            c.srcSubresource = c.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            c.extent = {src->w, src->h, 1};
            vkCmdCopyImage(rc().cmd, src->image, VK_IMAGE_LAYOUT_GENERAL, sc.raw->image, VK_IMAGE_LAYOUT_GENERAL, 1, &c);
            barrier();
            from = sc.raw.get();
        }
    }
    VkImage dst = sc.images[index];
    auto transition = [&](VkImageLayout a, VkImageLayout b, VkPipelineStageFlags2 src_stage, VkPipelineStageFlags2 dst_stage) {
        VkImageMemoryBarrier2 ib{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        ib.srcStageMask = src_stage;
        ib.srcAccessMask = a == VK_IMAGE_LAYOUT_UNDEFINED ? 0 : VK_ACCESS_2_TRANSFER_WRITE_BIT;
        ib.dstStageMask = dst_stage;
        ib.dstAccessMask = b == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR ? 0 : VK_ACCESS_2_TRANSFER_WRITE_BIT;
        ib.oldLayout = a, ib.newLayout = b;
        ib.srcQueueFamilyIndex = ib.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        ib.image = dst;
        ib.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.imageMemoryBarrierCount = 1;
        di.pImageMemoryBarriers = &ib;
        vkCmdPipelineBarrier2(rc().cmd, &di);
    };
    transition(VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
               VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT);
    VkClearColorValue black{};
    VkImageSubresourceRange rr{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    // fit: largest rectangle with the source's aspect ratio
    const double sa = double(from->w) / from->h, da = double(sc.extent.width) / sc.extent.height;
    uint32_t bw = sc.extent.width, bh = sc.extent.height;
    if (sa > da) bh = uint32_t(bw / sa + 0.5);
    else bw = uint32_t(bh * sa + 0.5);
    const int32_t bx = int32_t(sc.extent.width - bw) / 2, by = int32_t(sc.extent.height - bh) / 2;
    if (bw != sc.extent.width || bh != sc.extent.height) {
        vkCmdClearColorImage(rc().cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &rr);
        transition(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT);
    }
    VkImageBlit b{};
    b.srcSubresource = b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    b.srcOffsets[1] = {int32_t(from->w), int32_t(from->h), 1};
    b.dstOffsets[0] = {bx, by, 0};
    b.dstOffsets[1] = {bx + int32_t(bw), by + int32_t(bh), 1};
    vkCmdBlitImage(rc().cmd, from->image, VK_IMAGE_LAYOUT_GENERAL, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b,
                   (bw == from->w && bh == from->h) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
    transition(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
               VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
    VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    wait.semaphore = sc.acquired[slot];
    wait.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkSemaphoreSubmitInfo signal{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    signal.semaphore = sc.ready[index];
    signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    submit(&wait, &signal);
    sc.acquire_serial[slot] = serial_next - 1;
    VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &sc.ready[index];
    pi.swapchainCount = 1;
    pi.pSwapchains = &sc.chain;
    pi.pImageIndices = &index;
    const uint64_t present_begin = now_ns();
    m.unlock();
    r = vkQueuePresentKHR(ctx.queue, &pi);
    const uint64_t present_ns = now_ns() - present_begin;
    m.lock();
    st.t_present_call += present_ns;
    st.max_present_call = std::max(st.max_present_call, present_ns);
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) sc.stale = r == VK_ERROR_OUT_OF_DATE_KHR;
    else if (r != VK_SUCCESS) {
        static int logged = 0;
        if (logged++ < 5) log("native renderer: vkQueuePresentKHR failed (%d)", int(r));
    }
    ++sc.presented;
}

// Written next to the game's data whenever enough new pipelines were built (the process ends
// without a shutdown path, so there is no "on exit").
void Renderer::save_pipeline_cache() {
    const uint64_t saving_pipelines = pipelines_built.load(std::memory_order_relaxed);
    if (!opt.pipeline_cache || !pcache || pcache_writing.load()) return;
    pcache_saved_precompiled = precompiled.load();
    size_t n = 0;
    if (vkGetPipelineCacheData(ctx.device, pcache, &n, nullptr) != VK_SUCCESS || !n) return;
    auto data = std::make_shared<std::vector<char>>(n);
    if (vkGetPipelineCacheData(ctx.device, pcache, &n, data->data()) != VK_SUCCESS) return;
    data->resize(n);
    auto specs = std::make_shared<std::vector<DiskPipeSpec>>(pipe_specs);
    auto shaders_new = std::make_shared<std::vector<uint8_t>>(std::move(shader_disk_new));
    shader_disk_new.clear();
    const bool shaders_fresh = shader_disk_fresh && !shaders_new->empty();
    if (shaders_fresh) shader_disk_fresh = false;
    pcache_saved_pipelines = saving_pipelines;
    pcache_writing = true;
    // (the files are written on a thread of their own: neither the renderer lock nor the frame
    // waits for the disk)
    std::thread([this, data, specs, shaders_new, shaders_fresh, path = std::string(opt.pipeline_cache)] {
        if (!shaders_new->empty()) {  // appended: a file cut short by a crash loses only its last record
            const std::string sh_path = path + ".shaders";
            if (FILE* f = std::fopen(sh_path.c_str(), shaders_fresh ? "wb" : "ab")) {
                if (shaders_fresh) {
                    const std::string id = shader_disk_id();
                    std::fwrite(id.data(), 1, id.size(), f);
                }
                // zstd frames of about 1 MiB of whole records (a lookup decompresses one frame)
                const auto& nb = *shaders_new;
                for (size_t a = 0; a < nb.size();) {
                    size_t e = a;
                    while (e < nb.size() && e - a < (1u << 20)) {
                        uint32_t len;
                        std::memcpy(&len, nb.data() + e + 20, 4);
                        e += 24 + len;
                    }
                    std::vector<uint8_t> z(ZSTD_compressBound(e - a));
                    const size_t zn = ZSTD_compress(z.data(), z.size(), nb.data() + a, e - a, 6);
                    if (!ZSTD_isError(zn)) std::fwrite(z.data(), 1, zn, f);
                    a = e;
                }
                std::fclose(f);
            }
        }
        const std::string tmp = path + ".tmp";
        if (FILE* f = std::fopen(tmp.c_str(), "wb")) {
            const bool ok = std::fwrite(data->data(), 1, data->size(), f) == data->size();
            std::fclose(f);
            if (ok) std::remove(path.c_str()), std::rename(tmp.c_str(), path.c_str());
        }
        if (!specs->empty()) {
            const std::string sp_path = path + ".specs.v4", sp_tmp = sp_path + ".tmp";
            if (FILE* sf = std::fopen(sp_tmp.c_str(), "wb")) {
                const bool sok = std::fwrite(specs->data(), sizeof(DiskPipeSpec), specs->size(), sf) == specs->size();
                std::fclose(sf);
                if (sok) std::remove(sp_path.c_str()), std::rename(sp_tmp.c_str(), sp_path.c_str());
            }
        }
        pcache_writing = false;
    }).detach();
}

// End of a frame: limit how far the CPU runs ahead, and housekeeping.
void Renderer::end_frame() {
    const uint64_t frame_end_begin = now_ns();
    frame_ends.push_back(serial_next - 1);
    while (frame_ends.size() > opt.frames_in_flight) {
        // (with m held by the caller: released while waiting, so lists keep being recorded)
        if (timeline && serial_done < frame_ends.front()) {
            VkSemaphoreWaitInfo wi{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
            wi.semaphoreCount = 1, wi.pSemaphores = &timeline, wi.pValues = &frame_ends.front();
            const uint64_t tw = now_ns();
            m.unlock();
            vkWaitSemaphores(ctx.device, &wi, UINT64_MAX);
            m.lock();
            st.t_wait += now_ns() - tw;
        }
        wait_serial(frame_ends.front());
        frame_ends.pop_front();
    }
    retire_completed();
    if (st.frames % 120 == 0) evict_textures();
    // Use elapsed wall time, not frame count: a 30-frame interval was only 250 ms
    // at 120 FPS. Never serialize concurrently with loader pipeline construction.
    const uint64_t now = now_ns();
    if (st.frames >= 30 && (!pcache_last_attempt_ns || now - pcache_last_attempt_ns >= 10000000000ull)) {
        std::unique_lock lk(pipe_m, std::try_to_lock);
        if (lk.owns_lock() && (pipelines_built.load(std::memory_order_relaxed) != pcache_saved_pipelines ||
                               shader_disk_new.size() > (16u << 20) || precompiled != pcache_saved_precompiled)) {
            pcache_last_attempt_ns = now;
            save_pipeline_cache();
            const uint64_t ns = now_ns() - now;
            st.t_cache_save += ns;
            st.max_cache_save = std::max(st.max_cache_save, ns);
        }
    }
    const uint64_t ns = now_ns() - frame_end_begin;
    st.t_frame_end += ns;
    st.max_frame_end = std::max(st.max_frame_end, ns);
}

// Reads an image back and writes it as a PPM (8-bit; float formats are clamped to [0, 1],
// depth is shown as gray).
bool Renderer::save_image(Image* img, const char* path) {
    uint32_t bpp = 0;
    switch (img->format) {
    case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_R8G8B8A8_SRGB: case VK_FORMAT_B8G8R8A8_UNORM:
    case VK_FORMAT_B8G8R8A8_SRGB: case VK_FORMAT_A2B10G10R10_UNORM_PACK32: case VK_FORMAT_B10G11R11_UFLOAT_PACK32:
    case VK_FORMAT_R32_SFLOAT: case VK_FORMAT_R16G16_SFLOAT: case VK_FORMAT_R16G16_UNORM: case VK_FORMAT_D32_SFLOAT:
    case VK_FORMAT_D32_SFLOAT_S8_UINT: case VK_FORMAT_R32_UINT:
        bpp = 4;
        break;
    case VK_FORMAT_R16G16B16A16_SFLOAT: case VK_FORMAT_R32G32_SFLOAT: bpp = 8; break;
    case VK_FORMAT_R8_UNORM: bpp = 1; break;
    case VK_FORMAT_R16_SFLOAT: case VK_FORMAT_R16_UNORM: case VK_FORMAT_R8G8_UNORM: bpp = 2; break;
    case VK_FORMAT_R32G32B32A32_SFLOAT: bpp = 16; break;
    default: return false;
    }
    const uint32_t w = img->w, h = img->h;
    Buffer rb = make_buffer(uint64_t(w) * h * bpp, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);
    if (!rb.map) return false;
    begin_record();
    VkBufferImageCopy r{};
    r.imageSubresource = {img->depth ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT) : VkImageAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT), 0, 0, 1};
    r.imageExtent = {w, h, 1};
    vkCmdCopyImageToBuffer(rc().cmd, img->image, VK_IMAGE_LAYOUT_GENERAL, rb.buf, 1, &r);
    submit_and_wait();
    auto half = [](uint16_t hv) {
        const uint32_t e = hv >> 10 & 0x1F, m = hv & 0x3FF;
        float f = e == 0 ? m / 16777216.0f : e == 31 ? 65504.0f : std::ldexp(1.0f + m / 1024.0f, int(e) - 15);
        return (hv & 0x8000) ? -f : f;
    };
    auto u8 = [](float f) { return uint8_t(std::clamp(f, 0.0f, 1.0f) * 255.0f + 0.5f); };
    FILE* f = std::fopen(path, "wb");
    if (!f) {
        free_buffer(rb);
        return false;
    }
    std::fprintf(f, "P6 %u %u 255\n", w, h);
    std::vector<uint8_t> row(size_t(w) * 3);
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* src = rb.map + size_t(y) * w * bpp;
        for (uint32_t x = 0; x < w; ++x) {
            const uint8_t* p = src + size_t(x) * bpp;
            uint8_t c[3] = {};
            uint32_t v32;
            std::memcpy(&v32, p, std::min(bpp, 4u));
            switch (img->format) {
            case VK_FORMAT_B8G8R8A8_UNORM: case VK_FORMAT_B8G8R8A8_SRGB: c[0] = p[2], c[1] = p[1], c[2] = p[0]; break;
            case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_R8G8B8A8_SRGB: c[0] = p[0], c[1] = p[1], c[2] = p[2]; break;
            case VK_FORMAT_R8_UNORM: c[0] = c[1] = c[2] = p[0]; break;
            case VK_FORMAT_R8G8_UNORM: c[0] = p[0], c[1] = p[1]; break;
            case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
                c[0] = uint8_t((v32 & 0x3FF) >> 2), c[1] = uint8_t((v32 >> 10 & 0x3FF) >> 2), c[2] = uint8_t((v32 >> 20 & 0x3FF) >> 2);
                break;
            case VK_FORMAT_B10G11R11_UFLOAT_PACK32: {
                auto f11 = [&](uint32_t v, int mbits) {
                    const uint32_t e = v >> mbits, m = v & ((1u << mbits) - 1);
                    return e == 0 ? 0.0f : std::ldexp(1.0f + float(m) / float(1u << mbits), int(e) - 15);
                };
                c[0] = u8(f11(v32 & 0x7FF, 6)), c[1] = u8(f11(v32 >> 11 & 0x7FF, 6)), c[2] = u8(f11(v32 >> 22 & 0x3FF, 5));
                break;
            }
            case VK_FORMAT_R16G16B16A16_SFLOAT: {
                uint16_t hv[3];
                std::memcpy(hv, p, 6);
                c[0] = u8(half(hv[0])), c[1] = u8(half(hv[1])), c[2] = u8(half(hv[2]));
                break;
            }
            case VK_FORMAT_R16G16_SFLOAT: {
                uint16_t hv[2];
                std::memcpy(hv, p, 4);
                c[0] = u8(half(hv[0])), c[1] = u8(half(hv[1]));
                break;
            }
            case VK_FORMAT_R16_SFLOAT: {
                uint16_t hv;
                std::memcpy(&hv, p, 2);
                c[0] = c[1] = c[2] = u8(half(hv));
                break;
            }
            case VK_FORMAT_R16_UNORM: c[0] = c[1] = c[2] = p[1]; break;
            case VK_FORMAT_R16G16_UNORM: c[0] = p[1], c[1] = p[3]; break;
            case VK_FORMAT_R32_SFLOAT: case VK_FORMAT_D32_SFLOAT: case VK_FORMAT_D32_SFLOAT_S8_UINT: {
                float fv;
                std::memcpy(&fv, p, 4);
                c[0] = c[1] = c[2] = u8(fv);
                break;
            }
            case VK_FORMAT_R32_UINT: c[0] = p[0], c[1] = p[1], c[2] = p[2]; break;
            case VK_FORMAT_R32G32_SFLOAT: {
                float fv[2];
                std::memcpy(fv, p, 8);
                c[0] = u8(fv[0]), c[1] = u8(fv[1]);
                break;
            }
            case VK_FORMAT_R32G32B32A32_SFLOAT: {
                float fv[3];
                std::memcpy(fv, p, 12);
                c[0] = u8(fv[0]), c[1] = u8(fv[1]), c[2] = u8(fv[2]);
                break;
            }
            default: break;
            }
            std::memcpy(&row[size_t(x) * 3], c, 3);
        }
        std::fwrite(row.data(), 1, row.size(), f);
    }
    std::fclose(f);
    free_buffer(rb);
    return true;
}

void Renderer::dump(uint64_t addr, uint32_t, uint32_t, uint64_t frame) {
    if (!opt.frames_dir) return;
    char path[512];
    if (Image** disp = display_target(addr); disp && *disp) {
        std::snprintf(path, sizeof path, "%s/f%06llu.ppm", opt.frames_dir, (unsigned long long)frame);
        save_image(*disp, path);
    }
    // D1_NG_TARGETS: every render target this frame used, in creation order
    if (opt.dump_targets) {
        int n = 0;
        static const uint64_t max_pix = std::getenv("D1_NG_TARGETS_MAXPIX") ? std::strtoull(std::getenv("D1_NG_TARGETS_MAXPIX"), nullptr, 10) : ~0ull;
        static const std::vector<uint64_t> only = [] {  // D1_NG_TARGETS_BASES=<hex>,..: just these
            std::vector<uint64_t> v;
            if (const char* e = std::getenv("D1_NG_TARGETS_BASES"))
                for (const char* p = e; *p;) {
                    char* end;
                    v.push_back(std::strtoull(p, &end, 16));
                    p = *end ? end + 1 : end;
                }
            return v;
        }();
        for (auto& [k, img] : targets)
            if (img && img->last_used > frame_first_submit && uint64_t(img->w) * img->h <= max_pix && !img->is3d &&
                (only.empty() || std::find(only.begin(), only.end(), img->base) != only.end())) {
                std::snprintf(path, sizeof path, "%s/f%06llu_rt%02d_%llx_%ux%u_f%d.ppm", opt.frames_dir,
                              (unsigned long long)frame, n++, (unsigned long long)img->base, img->w, img->h,
                              int(img->format));
                save_image(img.get(), path);
            }
    }
    frame_first_submit = submit_seq.load();
}

}  // namespace

bool init(const Options& opt) {
    g = new Renderer;
    if (!g->init(opt)) {
        delete g;
        g = nullptr;
        return false;
    }
    return true;
}
bool active() { return g != nullptr; }
uint64_t constant_memory(void* base, uint64_t size) { return g ? g->constant_memory(base, size) : 0; }
uint64_t record_serial() { return g ? g->submit_seq.load() : 0; }
uint32_t constant_alignment() {
    return g ? g->cb_alignment() : 256;
}
bool records_done(uint64_t serial) {
    return !g || serial < g->records_floor.load(std::memory_order_acquire);
}
// Time the queue thread waits for the renderer lock (statistics; read by the slow-frame report).
static std::unique_lock<std::mutex> queue_lock() {
    const uint64_t t = now_ns();
    std::unique_lock lk(g->m);
    g_queue_lock_wait_ns += now_ns() - t;
    return lk;
}
ListRecording* recording_new() { return g ? reinterpret_cast<ListRecording*>(new Renderer::ListRecording) : nullptr; }
bool recording_add(ListRecording* l, Draw* const* items, size_t n) {
    return g && l && g->recording_add(*reinterpret_cast<Renderer::ListRecording*>(l), items, n);
}
bool draw_self_contained(const Draw* d) {
    if ((d->kind != Draw::Indexed && d->kind != Draw::Auto) || !d->material_ready ||
        d->native_tex_ready[0] != d->active_tex_mask[0] || d->native_tex_ready[1] != d->active_tex_mask[1])
        return false;
    auto needs = [&](unsigned slot, const Draw::Res& r) { return r.id && r.size && r.object && !(d->geo_captured >> slot & 1); };
    if (d->kind == Draw::Indexed && needs(16, d->ires)) return false;
    if (d->inline_vertices.empty())
        for (unsigned slot = 0; slot < 16; ++slot)
            if (needs(slot, d->vres[slot])) return false;
    return true;
}
bool recording_draw(ListRecording* l, Draw* d, bool self_contained) {
    return g && l && d && g->recording_draw(*reinterpret_cast<Renderer::ListRecording*>(l), d, self_contained);
}
bool draw_samples_targets_only(const Draw* d) {
    if ((d->kind != Draw::Indexed && d->kind != Draw::Auto) || !d->material_ready) return false;
    for (int s = 0; s < 2; ++s)
        for (uint32_t m = d->active_tex_mask[s] & ~d->native_tex_ready[s]; m; m &= m - 1)
            if (d->tex_res[s][__builtin_ctz(m)]) return false;
    auto needs = [&](unsigned slot, const Draw::Res& r) { return r.id && r.size && r.object && !(d->geo_captured >> slot & 1); };
    if (d->kind == Draw::Indexed && needs(16, d->ires)) return false;
    if (d->inline_vertices.empty())
        for (unsigned slot = 0; slot < 16; ++slot)
            if (needs(slot, d->vres[slot])) return false;
    return true;
}
bool recording_end(ListRecording* l, uint32_t& handle) {
    if (!g || !l) return false;
    auto* r = reinterpret_cast<Renderer::ListRecording*>(l);
    const bool ok = g->recording_end(*r, handle);
    delete r;
    return ok;
}
void recording_abort(ListRecording* l) {
    if (!g || !l) return;
    auto* r = reinterpret_cast<Renderer::ListRecording*>(l);
    g->recording_abort(*r);
    delete r;
}
void apply_memory_writes(Draw* const* items, size_t count) {
    if (!g || !count) return;
    auto lk = queue_lock();
    g->run_copies(items, count, true);
}
void native_texture_event(uint64_t obj, uint64_t res, bool moved) {
    if (g) g->native_texture_event(obj, res, moved);
}
void resolve_material(Draw* d, unsigned parts) {
    if (g && d) g->resolve_material(d, parts);
}
uint64_t material_generation() {
    // (each counter only grows, so the sum changes whenever one of them does)
    return g ? g->ntex_gen.load(std::memory_order_acquire) + g->shader_mask_epoch.load(std::memory_order_acquire) +
                   g->nbuf_gen.load(std::memory_order_acquire)
             : 0;
}

void prefetch_shader_pair(const uint8_t* vs_obj, const uint8_t* ps_obj) {
    if (!g) return;
    if (vs_obj) {
        const uint64_t res = g->opt.res_current ? g->opt.res_current(uint64_t(vs_obj)) : 0;
        if (res) g->prefetch({2, {}, uint64_t(vs_obj), 0, res, uint64_t(vs_obj)});
    }
    if (ps_obj) {
        const uint64_t res = g->opt.res_current ? g->opt.res_current(uint64_t(ps_obj)) : 0;
        if (res) g->prefetch({3, {}, uint64_t(ps_obj), 0, res, uint64_t(ps_obj)});
    }
}
void native_buffer_event(uint64_t obj, uint64_t res, uint64_t base, uint64_t size, bool index) {
    if (g) g->native_buffer_event(obj, res, base, size, index);
}
void* dynamic_buffer_memory(uint64_t obj, uint64_t bytes) { return g ? g->dynamic_buffer_memory(obj, bytes) : nullptr; }
void prefetch_shader(const uint8_t* shader, bool vs, uint64_t res, uint64_t obj) {
    if (!g || !res || !shader) return;
    g->prefetch({uint8_t(vs ? 2 : 3), {}, uint64_t(shader), 0, res, obj});
}
void display_buffers(int start, const uint64_t* bases, int n) { if (g) g->display_buffers(start, bases, n); }
void target_record_filled(const uint32_t* rec) {
    if (!g) return;
    std::lock_guard lk(g->m);
    if (rec[0] & 0x10000) g->record_filled(rec);
    else if (rec[0] & 0x20000) g->record_tsharp_only(rec);
}
void target_record_released(const uint32_t* rec) {
    if (!g || !(rec[0] & 0x10000)) return;
    std::lock_guard lk(g->m);
    g->record_released(rec);
}
uintptr_t record_target(const uint32_t* t) { return g ? g->find_desc(t) : 0; }
uint64_t record_target_generation() { return g ? g->desc_gen.load(std::memory_order_acquire) : 0; }
void texture_written(const uint32_t* tsharp) {
    if (g && tsharp) g->texture_written(tsharp);
}
uint64_t texture_source_writes() { return g ? g->source_writes.exchange(0) : 0; }
void cpu_wrote(uint64_t addr, uint64_t size) {
    if (!g || addr < 0x10000) return;
    std::lock_guard lk(g->dyn_m);
    g->dyn_q.push_back({addr, size});
}
void after_gpu(std::function<void()> fn) {
    if (!g) return fn();
    uint64_t serial;
    {
        std::lock_guard lk(g->m);
        serial = g->serial_next - 1;
        g->retire_completed();
    }
    std::unique_lock dl(g->done_m);
    if (g->done_q.empty() && g->serial_done_seen.load() >= serial) {
        dl.unlock();
        return fn();  // (nothing pending: as a GPU that is already idle)
    }
    if (!g->done_thread.joinable()) g->done_thread = std::thread([] { g->completion_loop(); });
    g->done_q.push_back({serial, std::move(fn)});
    g->done_cv.notify_one();
}

void Renderer::completion_loop() {
    for (;;) {
        Done d;
        {
            std::unique_lock dl(done_m);
            done_cv.wait(dl, [&] { return !done_q.empty(); });
            d = std::move(done_q.front());
        }
        if (timeline) {  // (without the renderer's lock: recording goes on)
            if (serial_done_seen.load() < d.serial) {
                VkSemaphoreWaitInfo wi{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
                wi.semaphoreCount = 1, wi.pSemaphores = &timeline, wi.pValues = &d.serial;
                const VkResult result = vkWaitSemaphores(ctx.device, &wi, UINT64_MAX);
                if (result != VK_SUCCESS) {
                    log("native renderer: GPU completion timeline wait failed (%d)", int(result));
                    std::_Exit(1);
                }
            }
            for (;;) {  // the results of every submission up to it, into guest memory, in order
                std::pair<uint64_t, uint32_t> e;
                {
                    std::lock_guard dl(done_m);
                    if (done_subs.empty() || done_subs.front().first > d.serial) break;
                    e = done_subs.front();
                    done_subs.pop_front();
                }
                write_results(e.second, e.first);
            }
        } else {
            std::lock_guard lk(m);
            wait_serial(d.serial);
        }
        d.fn();
        std::lock_guard dl(done_m);
        done_q.pop_front();
    }
}

void submit_recorded(const std::vector<uint32_t>& handles) {
    if (!g) return;
    auto lk = queue_lock();
    g->submit_recorded(handles);
}
void discard_recorded(uint32_t handle) {
    if (!g) return;
    std::lock_guard lk(g->m);
    g->discard_recorded(handle);
}
void flip(uint64_t addr, uint32_t w, uint32_t h, uint64_t frame, bool dump) {
    if (!g) return;
    std::lock_guard lk(g->m);
    if (g->st.frames == g->passlog_frame) {
        int i = 0;
        log("ng frame %llu (flip %llu):", (unsigned long long)g->st.frames, (unsigned long long)frame);
        for (auto& pl : g->passlog)
            log("ng pass %3d: c %llx %llx %llx %llx d %llx | %u draws %u clears | vs %llx ps %llx from %#llx |%s", i++,
                (unsigned long long)pl.c[0], (unsigned long long)pl.c[1], (unsigned long long)pl.c[2],
                (unsigned long long)pl.c[3], (unsigned long long)pl.d, pl.draws, pl.clears,
                (unsigned long long)pl.first_vs, (unsigned long long)pl.first_ps, (unsigned long long)pl.caller,
                pl.tex.c_str());
    }
    if (g->st.frames == g->passlog_frame && !g->frame_draws.empty()) {
        std::string line;
        uint64_t total = 0;
        for (auto& [k, v] : g->frame_draws) {
            char b[64];
            std::snprintf(b, sizeof b, " %llx:%llu/%llu", (unsigned long long)k, (unsigned long long)v.first,
                          (unsigned long long)v.second);
            line += b;
            total += v.first;
        }
        log("ng drawstats flip %llu: %llu draws |%s", (unsigned long long)frame, (unsigned long long)total, line.c_str());
        g->frame_draws.clear();
    }
    if (g->st.frames == g->passlog_frame && !g->traces.empty()) {
        vkDeviceWaitIdle(g->ctx.device);
        // <frames dir>/trace.bin: per draw a header (ps, vs, caller, blend, count, bytes) and the pixels
        char path[512];
        std::snprintf(path, sizeof path, "%s/trace_%06llu.bin", g->opt.frames_dir ? g->opt.frames_dir : ".", (unsigned long long)frame);
        if (FILE* f = std::fopen(path, "wb")) {
            for (const auto& t : g->traces) {
                const uint64_t hdr[6] = {t.ps, t.vs, t.caller, t.blend, t.count, uint64_t(t.w) * t.bytes};
                std::fwrite(hdr, 8, 6, f);
                std::fwrite(g->ring.map + t.off, 1, uint64_t(t.w) * t.bytes, f);
            }
            std::fclose(f);
        }
        log("ng trace: %zu draws written to %s", g->traces.size(), path);
        g->traces.clear();
    }
    if (g->st.frames == g->passlog_frame && --g->passlog_count) {
        g->passlog.clear();
        ++g->passlog_frame;
    }
    ++g->st.frames;
    if (addr) g->present(addr);
    if (dump && addr) g->dump(addr, w, h, frame);
    else g->frame_first_submit = g->submit_seq.load();
    g->end_frame();
}
void request_passlog(uint32_t frames) {
    if (!g) return;
    std::lock_guard lk(g->m);
    g->passlog.clear();
    g->passlog_frame = g->st.frames + 1;
    g->passlog_count = frames;
    if (std::getenv("D1_NG_SNAP_DEBUG")) g->debug = true, g->debug_from = g->passlog_frame, g->debug_lines = 0;
    if (std::getenv("D1_NG_SNAP_RELOAD")) g->reload_all = true;  // (testing) copy every texture again
}
void precompile_shader(const uint8_t* obj, bool vs) {
    if (g) g->precompile_shader(obj, vs);
}

Counters counters() {
    if (!g) return {};
    return {g->st.pipelines, g->st.shaders, g->st.textures, g->st.bytes_tex, g->st.draws, g->st.t_translate.load(),
            g->st.t_pipeline_build.load(), g->st.t_tex_load};
}

uint64_t presented_frames() { return g ? g->sc.presented : 0; }
const char* gpu_name() { return g ? g->ctx.name : ""; }

static std::atomic<uint32_t> g_toggles{0};
uint32_t debug_toggles() { return g_toggles.load(std::memory_order_relaxed); }
void flip_debug_toggle(int bit) {
    const uint32_t v = g_toggles.fetch_xor(1u << bit) ^ (1u << bit);
    static const char* names[] = {"occlusion queries", "waiting for readbacks (inverted: F6 turns waiting ON)", "(nothing)", "geometry cache"};
    log("native renderer: %s %s (F%d)", bit < 4 ? names[bit] : "?", (v >> bit & 1) ? "OFF" : "on", 5 + bit);
}
const char* debug_toggle_text() {
    static thread_local char buf[96];
    const uint32_t v = debug_toggles();
    buf[0] = 0;
    if (v & 1) std::strcat(buf, " [F5 queries off]");
    if (v & 2) std::strcat(buf, " [F6 readback wait flipped]");
    if (v & 8) std::strcat(buf, " [F8 geometry cache off]");
    return buf;
}
void print_stats() {
    if (!g) return;
    std::lock_guard lk(g->m);
    auto& s = g->st;
    log("native renderer: %llu frames, %llu submissions | %llu draws, %llu clears, %llu skipped | %u render states, %llu pipelines, "
        "%llu shaders (%llu failed), %llu textures (%llu dropped), %llu targets | ring peak %.1f MiB | "
        "image memory %.0f MiB in %zu blocks",
        (unsigned long long)s.frames, (unsigned long long)s.submits, (unsigned long long)s.draws,
        (unsigned long long)s.clears, (unsigned long long)s.skipped, g_state_count.load(), (unsigned long long)s.pipelines,
        (unsigned long long)s.shaders, (unsigned long long)s.bad_shaders, (unsigned long long)s.textures,
        (unsigned long long)s.evicted, (unsigned long long)s.targets, double(s.ring_peak) / 1048576.0,
        double(g->heap.used) / 1048576.0, g->heap.blocks.size());
    const double fr = double(std::max<uint64_t>(1, s.frames));
    log("native renderer: copied per frame (average): vertices %.1f MiB, indices %.1f MiB, constants %.1f MiB, "
        "textures %.1f MiB | geometry cache: %.1f MiB uploaded per frame, %.0f hits per frame, %.0f MiB held | "
        "%llu texture reloads (%llu torn, %llu in place), %llu torn geometry copies, %llu targets rewritten by the CPU, %llu textures with rebuilt mips", double(s.bytes_vtx) / fr / 1048576.0, double(s.bytes_idx) / fr / 1048576.0,
        double(s.bytes_cb) / fr / 1048576.0, double(s.bytes_tex) / fr / 1048576.0, double(s.bytes_geo) / fr / 1048576.0,
        double(s.geo_hits) / fr, double(g->geo_bytes) / 1048576.0, (unsigned long long)s.tex_reloads,
        (unsigned long long)s.tex_torn, (unsigned long long)s.tex_inplace, (unsigned long long)s.geo_torn,
        (unsigned long long)s.target_writes, (unsigned long long)s.mips_filled);
    if (const double f = double(s.frames - s.t_frames); f > 0)
        log("native renderer: CPU per frame: pre-pass %.2f ms, pipelines %.2f ms, geometry %.2f ms, descriptors %.2f ms, "
            "commands %.2f ms, submit %.2f ms, waiting for the GPU %.2f ms", double(s.t_pre) / f / 1e6,
            double(s.t_pipe) / f / 1e6, double(s.t_geo) / f / 1e6, double(s.t_desc) / f / 1e6, double(s.t_idx + s.t_pbeg + s.t_vbind + s.t_state + s.t_cmd) / f / 1e6,
            double(s.t_submit) / f / 1e6, double(s.t_wait) / f / 1e6);
    if (const double f = double(s.frames - s.t_frames); f > 0)
        log("native renderer: presentation ms avg/max: acquire %.2f/%.2f, queue present %.2f/%.2f, frame end %.2f/%.2f (cache save %.2f/%.2f)",
            double(s.t_acquire) / f / 1e6, double(s.max_acquire) / 1e6,
            double(s.t_present_call) / f / 1e6, double(s.max_present_call) / 1e6,
            double(s.t_frame_end) / f / 1e6, double(s.max_frame_end) / 1e6,
            double(s.t_cache_save) / f / 1e6, double(s.max_cache_save) / 1e6);
    if (s.gpu_span_count) {
        const double f = double(std::max<uint64_t>(1, s.frames - s.t_frames));
        log("native renderer: GPU timestamp spans: %.2f ms summed per frame, %.3f ms mean / %.3f ms max per completed submission (%llu samples; spans may overlap)",
            s.gpu_span_ns / f / 1e6, s.gpu_span_ns / double(s.gpu_span_count) / 1e6,
            s.gpu_span_max_ns / 1e6, (unsigned long long)s.gpu_span_count);
        s.gpu_span_ns = s.gpu_span_max_ns = 0;
        s.gpu_span_count = 0;
        std::lock_guard lk(g->pass_timing_m);
        if (!g->pass_timing.empty()) {
            std::vector<std::pair<std::tuple<uint32_t, uint32_t, uint32_t, uint32_t, bool>, Renderer::PassTiming>> v(g->pass_timing.begin(),
                                                                                                         g->pass_timing.end());
            std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second.ns > b.second.ns; });
            double br_ns = 0, br_draws = 0, all_draws = 0;
            for (auto& [k, e] : v) {
                all_draws += double(e.draws), br_draws += double(e.branchy);
                if (e.draws) br_ns += e.ns * double(e.branchy) / double(e.draws);
            }
            log("native renderer: GPU time in render passes %.2f ms per frame; %.0f%% of their draws use a pixel shader with "
                "branches (the passes' time split by draws: %.2f ms per frame)",
                g->pass_timing_total_ns / f / 1e6, all_draws ? 100.0 * br_draws / all_draws : 0.0, br_ns / f / 1e6);
            for (size_t k = 0; k < v.size() && k < 12; ++k) {
                auto& [key, e] = v[k];
                log("native renderer:   pass %ux%u format %u x%u%s: %.2f ms per frame, %.1f passes, %.0f draws (%.0f with "
                    "branches) per frame",
                    std::get<0>(key), std::get<1>(key), std::get<2>(key), std::get<3>(key), std::get<4>(key) ? " +depth" : "",
                    e.ns / f / 1e6, double(e.passes) / f, double(e.draws) / f, double(e.branchy) / f);
            }
            g->pass_timing.clear();
            g->pass_timing_total_ns = 0;
        }
    }
    if (const double n = double(s.draws - s.t_draws); n > 0)
        log("native renderer: per draw (%.0f draws per frame, %.0f%% recorded in parallel): pipeline %.0f ns, geometry %.0f ns, "
            "descriptors %.0f ns, commands %.0f ns (index preparation %.0f, pass begin %.0f, pipeline, constants and vertex buffers %.0f, "
            "fixed-function state %.0f, the draw %.0f) "
            "(summed over threads) | pipeline memo %llu hits, %llu misses (%llu by target changes)",
            n / std::max(1.0, double(s.frames - s.t_frames)), 100.0 * double(g->par_draws) / n, double(s.t_pipe) / n, double(s.t_geo) / n,
            double(s.t_desc) / n, double(s.t_idx + s.t_pbeg + s.t_vbind + s.t_state + s.t_cmd) / n, double(s.t_idx) / n,
            double(s.t_pbeg) / n, double(s.t_vbind) / n, double(s.t_state) / n, double(s.t_cmd) / n, (unsigned long long)s.memo_hits, (unsigned long long)s.memo_misses,
            (unsigned long long)s.memo_gen);
    if (std::getenv("D1_NG_LOG_GEN"))
        log("native renderer: target generation bumps: new/changed binding %llu, same-size alias %llu, new color %llu, new depth %llu, CPU rewrite %llu",
            (unsigned long long)g->gen_why[0], (unsigned long long)g->gen_why[1], (unsigned long long)g->gen_why[2],
            (unsigned long long)g->gen_why[3], (unsigned long long)g->gen_why[4]);
    log("native renderer: hot path reuse: %llu unchanged native material stages, %llu inline draws in %llu fixed-attachment runs",
        (unsigned long long)g->native_stage_reuse,(unsigned long long)g->inline_run_draws,
        (unsigned long long)g->inline_runs);
    log("native renderer: native indexed draw batching: %llu follower draws bypassed CPU preparation, %llu multi-draw indirect calls",
        (unsigned long long)g->batched_draws,(unsigned long long)g->indirect_batches);
    g->batched_draws=g->indirect_batches=0;
    log("native renderer: persistent native material views: %llu hits, %llu misses",
        (unsigned long long)g->native_view_cache_hits,(unsigned long long)g->native_view_cache_misses);
    g->native_view_cache_hits=g->native_view_cache_misses=0;
    {
        // Same interval as "CPU per frame" (these counters reset with it), not the whole run.
        const double fi = double(std::max<uint64_t>(1, s.frames - s.t_frames));
        log("native renderer: CPU detail ms/frame: pre-pass = writes %.2f + targets %.2f + material preparation %.2f (shader identity %.2f, shader slot masks %.2f) + geometry preparation %.2f; feedback %.2f, run binding resolution %.2f, worker wall %.2f (wait %.2f)",
            g->t_pre_writes/fi/1e6,double(s.t_tgt)/fi/1e6,g->t_pre_views/fi/1e6,g->t_pre_shader_ident/fi/1e6,g->t_pre_shader_mask/fi/1e6,g->t_pre_geometry/fi/1e6,
            g->t_run_feedback/fi/1e6,g->t_run_resolve/fi/1e6,g->t_run_worker_wall/fi/1e6,g->t_run_worker_wait/fi/1e6);
    }
    g->t_pre_shader_ident=g->t_pre_shader_mask=0;
    g->t_pre_writes=g->t_pre_views=g->t_pre_geometry=g->t_run_feedback=g->t_run_resolve=g->t_run_worker_wall=g->t_run_worker_wait=0;
    log("native renderer: %llu prepared native geometry bindings consumed without recording-thread resource lookup",(unsigned long long)g->native_geometry_bindings);
    g->native_geometry_bindings=0;
    log("native renderer: geometry read on the CPU: %llu from native index copies, %llu from engine memory, %llu rejected",
        (unsigned long long)g->geometry_owned_range_reads.exchange(0),
        (unsigned long long)g->geometry_current_range_reads.exchange(0),
        (unsigned long long)g->geometry_range_rejects.exchange(0));
    log("native renderer: grouped queue submissions %llu, driver calls avoided %llu",(unsigned long long)g->grouped_submissions,(unsigned long long)g->queue_calls_saved);
    g->grouped_submissions=g->queue_calls_saved=0;
    g->native_stage_reuse=g->inline_run_draws=g->inline_runs=0;
    s.memo_hits = s.memo_misses = s.memo_gen = 0, g->par_draws = g->par_runs = 0;
    if (const double f = double(s.frames - s.t_frames); f > 0 && g->list_rec)
        log("native renderer: lists recorded on the engine's threads: %.1f per frame, %.2f ms per frame of their time "
            "(%.2f ms waiting for the renderer lock) | submitting them %.2f ms per frame",
            double(g->lr_lists.exchange(0)) / f, double(g->lr_ns.exchange(0)) / f / 1e6, double(g->lr_wait_ns.exchange(0)) / f / 1e6,
            double(g->lr_sub_ns.exchange(0)) / f / 1e6);
    if (const double f = double(s.frames - s.t_frames); f > 0 && g->list_rec) {
        double p[7];
        for (int k = 0; k < 7; ++k) p[k] = double(g->lr_phase[k].exchange(0)) / f / 1e6;
        const double pre_free = double(g->lr_pre_free.exchange(0)) / f / 1e6;
        p[0] -= pre_free;
        const double runs = double(g->lr_runs.exchange(0)), locked_runs = double(g->lr_resolve_locked.exchange(0));
        log("native renderer: engine-thread recording ms/frame: under the lock: pre-pass %.2f, targets %.2f, feedback %.2f (%.0f%% of runs "
            "needed the lock), pass begin %.2f | list ends %.2f (the lock only for the statistics and the slot) | resolve %.2f (%.0f%% of runs needed the lock: new lookups %llu, feedback copies %llu) | without the lock: texture views %.2f, draws %.2f",
            p[0], p[1], p[2], runs > 0 ? 100.0 * double(g->lr_fb_locked.exchange(0)) / runs : 0.0, p[4], p[6], p[3], runs > 0 ? 100.0 * locked_runs / runs : 0.0,
            (unsigned long long)g->lr_lock_why[1].exchange(0),
            (unsigned long long)g->lr_lock_why[2].exchange(0), pre_free, p[5]);
        const double fast = double(g->lr_fast_draws.exchange(0)), slow = double(g->lr_slow_draws.exchange(0));
        const double tgt = double(g->lr_target_draws.exchange(0)), refused = double(g->lr_refused_draws.exchange(0));
        if (fast + slow + tgt > 0)
            log("native renderer: draws recorded at the call: %.0f per frame into the open pass (%.0f of them sampling targets), "
                "%.0f per frame through a run; %.0f per frame refused at resolution",
                (fast + tgt) / f, tgt / f, slow / f, refused / f);
    }
    if (const double f = double(s.frames - s.t_frames); f > 0)
        log("native renderer: pre-pass per frame: targets %.2f ms, texture checks %.2f ms (%.0f, %.0f unwatched), texture loads %.2f ms "
            "(detile %.2f, mip check %.2f, protect %.2f, new images %.2f)",
            double(s.t_tgt) / f / 1e6, double(s.t_tex_hit) / f / 1e6, double(s.tex_checks) / f, double(s.tex_unwatched) / f,
            double(s.t_tex_load) / f / 1e6, double(s.t_detile) / f / 1e6, double(s.t_fill) / f / 1e6,
            double(s.t_watch) / f / 1e6, double(s.t_mkimg) / f / 1e6);
    if (const double f = double(s.frames - s.t_frames); f > 0)
        log("native renderer: new images per frame: vkCreateImage %.2f ms, memory %.2f ms (%.0f free ranges scanned, %llu new blocks), bind %.2f ms, view %.2f ms",
            double(s.t_vkimg) / f / 1e6, double(s.t_heap) / f / 1e6, double(s.heap_scans) / f, (unsigned long long)s.heap_blocks_new, double(s.t_bind) / f / 1e6, double(s.t_view) / f / 1e6);
    s.t_bind = s.t_view = 0;
    if (s.res_hits || s.geo_res_hits || s.res_moves || s.geo_res_moves)
        log("native renderer: engine resources (no write tracking): textures %llu kept, %llu moved with the same contents, %llu changed | "
            "buffers %llu kept, %llu moved with the same contents, %llu changed",
            (unsigned long long)s.res_hits, (unsigned long long)s.res_moves, (unsigned long long)s.res_changed,
            (unsigned long long)s.geo_res_hits, (unsigned long long)s.geo_res_moves, (unsigned long long)s.geo_res_changed);
    if (s.res_verify_ok || s.res_verify_missed)
        log("native renderer: verify engine textures: %llu unchanged, %llu CHANGED WITHOUT AN EVENT", (unsigned long long)s.res_verify_ok,
            (unsigned long long)s.res_verify_missed);
    s.res_verify_ok = s.res_verify_missed = 0;
    s.res_hits = s.res_moves = s.res_changed = s.geo_res_hits = s.geo_res_moves = s.geo_res_changed = 0;
    if (const double f = double(s.frames - s.t_frames); f > 0) {
        uint64_t texels = 0, big = 0;
        for (auto& [k, v] : s.unreg_tex) texels += v, big += v > 65536;
        log("native renderer: memory that is no engine resource: %zu dynamic textures (%.1f KiB, %llu over 64K)",
            s.unreg_tex.size(), double(texels) / 1024.0, (unsigned long long)big);
        log("native renderer: geometry outside the engine's buffers (BLOCKER, draws skipped): %llu draws | index ranges outside their buffer %.0f per frame",
            (unsigned long long)s.geo_unowned, double(s.why_ib_range) / f);
        s.why_ib_range = 0;
            log("native renderer: dynamic memory (no write tracking): %llu CPU writes announced, %llu copies made stale (%llu render targets), %zu ranges tracked%s",
                (unsigned long long)g->dyn_events, (unsigned long long)g->dyn_bumps, (unsigned long long)g->dyn_target_bumps, g->dyn_mem.size(),
                (" | contents compared: " + std::to_string(g->dyn_verify_hits) + " unchanged, " + std::to_string(g->dyn_verify_missed) +
                 " changed without an event, " + std::to_string(g->dyn_late) + " changed after the list ended").c_str());
        g->dyn_events = g->dyn_bumps = g->dyn_verify_hits = g->dyn_verify_missed = g->dyn_target_bumps = g->dyn_late = 0;
        log("native renderer: local reads: %llu runs (%llu draws) read the colour attachment they write at their own pixel, in place | "
            "not: %llu shader not compiled, %llu not provably at the own pixel, %llu constants not 1/size, %llu view not the image, "
            "%llu swizzled, %llu not colour attachment 0-3, %llu read by a vertex shader or as stencil, %llu no read found",
            (unsigned long long)g->local_read_runs, (unsigned long long)g->local_read_draws, (unsigned long long)g->local_read_no[0],
            (unsigned long long)g->local_read_no[1], (unsigned long long)g->local_read_no[2], (unsigned long long)g->local_read_no[3],
            (unsigned long long)g->local_read_no[4], (unsigned long long)g->local_read_no[5], (unsigned long long)g->local_read_no[6],
            (unsigned long long)g->local_read_no[7]);
        g->local_read_runs = g->local_read_draws = 0;
        std::fill(std::begin(g->local_read_no), std::end(g->local_read_no), 0);
        log("native renderer: feedback loops: %llu runs sample an attachment they do not write (read in place), %llu a depth aspect while they "
            "write the stencil (read in place) | %llu target "
            "snapshots copied (%llu of an aspect the run also writes, %llu of a depth aspect while the run writes the other, %llu "
            "other), "
            "%llu reused | texture copies made stale by copy commands %llu, by CPU writes %llu",
            (unsigned long long)g->sampled_in_place, (unsigned long long)g->sampled_depth_in_place,
            (unsigned long long)g->snap_copies, (unsigned long long)g->snap_written,
            (unsigned long long)g->snap_ro_depth, (unsigned long long)g->snap_ro_color, (unsigned long long)g->snap_reused,
            (unsigned long long)g->dma_stale, (unsigned long long)g->cpu_stale);
        g->snap_written = g->snap_ro_depth = g->snap_ro_color = g->sampled_in_place = g->sampled_depth_in_place = 0;
        log("native renderer: engine sync points %llu: %llu ordered by their pass's end, %llu with no GPU work since the "
            "last barrier (no barrier recorded)",
            (unsigned long long)g->syncs.exchange(0), (unsigned long long)g->syncs_at_pass_end.exchange(0),
            (unsigned long long)g->syncs_coalesced.exchange(0));
        log("native renderer: engine target flushes %llu: targets %llu readable at their pass's end, %llu given a barrier "
            "(%llu ending a pass), %llu already readable, %llu with no image | draws sampling an unflushed target %llu",
            (unsigned long long)g->target_flushes.exchange(0), (unsigned long long)g->flush_at_pass_end.exchange(0),
            (unsigned long long)g->flush_now.exchange(0), (unsigned long long)g->flush_split_pass.exchange(0),
            (unsigned long long)g->flush_clean.exchange(0), (unsigned long long)g->flush_no_image.exchange(0),
            (unsigned long long)g->unflushed_samples.exchange(0));
        log("native renderer: passes ended %llu, attachments ordered before a later pass or copy %llu (other passes overlap)",
            (unsigned long long)g->pass_ends.exchange(0), (unsigned long long)g->attach_orders.exchange(0));
        log("native renderer: feedback snapshot allocation failures %llu", (unsigned long long)g->snap_failed);
        g->snap_failed=0;
        if (const uint64_t expired = g->expired_gpu_results.exchange(0))
            log("native renderer: %llu delayed results rejected (mapping expired or unwritable)", (unsigned long long)expired);
        {
            size_t live = 0;
            {
                std::shared_lock lk(g->ntex_mu);
                for (const auto& [o, e] : g->ntex) live += e.img != nullptr;
            }
            log("native renderer: native textures: %zu live, %llu events, %llu uploads (%.1f MiB), %llu top mips dropped, "
                "%llu images created, %llu retired, %llu rejected, %llu draws before first upload, %llu registered textures not owned, "
                "%llu view lookups (%llu resolved, %llu table changes) | loader %.1f ms, "
                "engine-thread copies %.1f ms",
                live, (unsigned long long)g->ntex_events.exchange(0), (unsigned long long)g->ntex_uploads.exchange(0),
                double(g->ntex_bytes.exchange(0)) / 1048576.0, (unsigned long long)g->ntex_drops.exchange(0),
                (unsigned long long)g->ntex_created.exchange(0), (unsigned long long)g->ntex_retired.exchange(0),
                (unsigned long long)g->ntex_rejected.exchange(0), (unsigned long long)g->ntex_unready.exchange(0),
                (unsigned long long)g->ntex_unowned.exchange(0),
                (unsigned long long)g->ntex_lookups.exchange(0), (unsigned long long)g->ntex_misses.exchange(0),
                (unsigned long long)(g->ntex_gen.load() - g->ntex_gens.exchange(g->ntex_gen.load())),
                double(g->ntex_ns.exchange(0)) / 1e6, double(g->ntex_snapshot_ns.exchange(0)) / 1e6);
            size_t blive = 0, bready = 0;
            {
                std::shared_lock lk(g->nbuf_mu);
                blive = g->nbuf.size();
                for (const auto& [o, e] : g->nbuf) bready += e.block >= 0;
            }
            size_t dlive = 0;
            {
                std::shared_lock lk(g->nbuf_mu);
                dlive = g->dyn.size();
            }
            log("native renderer: native buffers: %zu live (%zu uploaded), %llu events (%llu moves kept), %llu uploads "
                "(%.1f MiB, %.1f ms), %llu at first use, %llu retired, %llu rejected | %llu lookups: %llu not uploaded yet, "
                "%llu not engine buffers | engine-written: %zu live, %llu new allocations (%.1f MiB) written in place, %llu refused",
                blive, bready, (unsigned long long)g->nbuf_events.exchange(0), (unsigned long long)g->nbuf_moves.exchange(0),
                (unsigned long long)g->nbuf_uploads.exchange(0), double(g->nbuf_bytes.exchange(0)) / 1048576.0,
                double(g->nbuf_ns.exchange(0)) / 1e6, (unsigned long long)g->nbuf_first_use.exchange(0),
                (unsigned long long)g->nbuf_retired.exchange(0), (unsigned long long)g->nbuf_rejected.exchange(0),
                (unsigned long long)g->nbuf_lookups.exchange(0), (unsigned long long)g->nbuf_unready.exchange(0),
                (unsigned long long)g->nbuf_unowned.exchange(0), dlive, (unsigned long long)g->dyn_allocs.exchange(0),
                double(g->dyn_bytes.exchange(0)) / 1048576.0, (unsigned long long)g->dyn_failed.load());
        }
        if (g->lt_on)
            log("native renderer: lifetime check: %llu geometry bindings checked, %llu of freed memory, %llu freed while a draw could still read them",
                (unsigned long long)g->lt_refs_n.load(), (unsigned long long)g->lt_stale.load(), (unsigned long long)g->lt_early.load());
        log("native renderer: texture failures since last report: %llu mapped range, %llu split descriptor, %llu upload, %llu valid low chains retained",
            (unsigned long long)g->texture_range_rejects,(unsigned long long)g->split_descriptor_rejects,
            (unsigned long long)g->texture_upload_failures,(unsigned long long)g->split_partial_kept);
        g->texture_range_rejects=g->split_descriptor_rejects=g->texture_upload_failures=g->split_partial_kept=0;
        log("native renderer: fast resident descriptor hits %llu, worker ring reserved %.1f MiB / payload %.1f MiB",
            (unsigned long long)g->resident_descriptor_hits,
            double(g->ring_worker_reserved)/1048576.0,double(g->ring_worker_payload)/1048576.0);
        g->resident_descriptor_hits=g->ring_worker_reserved=g->ring_worker_payload=0;
        {
            std::lock_guard pl(g->pass_stats_m);
            size_t multi = 0, most = 0;
            for (auto& [p, n] : g->pass_lists) multi += n > 1, most = std::max<size_t>(most, n);
            const double fr2 = double(std::max<uint64_t>(1, s.frames - s.t_frames));
            log("native renderer: engine passes: %.0f per frame, %.1f%% recorded in several lists (at most %zu lists)",
                double(g->pass_lists.size()) / fr2, g->pass_lists.empty() ? 0.0 : 100.0 * double(multi) / double(g->pass_lists.size()), most);
            g->pass_lists.clear(), g->pass_draws = 0;
        }
        log("native renderer: render-target records: %llu filled (%llu new images), %llu released; target bindings: %llu by record, %llu display buffers, %llu with no owner (blocker); "
            "sampled targets: %llu resolutions of a T# a record's fill made; CPU-written texture views %llu (%llu copied at the draw: written since); T#-only records %llu",
            (unsigned long long)g->rec_fills, (unsigned long long)g->rec_made, (unsigned long long)g->rec_releases,
            (unsigned long long)g->binds_by_record, (unsigned long long)g->binds_display, (unsigned long long)g->binds_unrecorded, (unsigned long long)g->rec_samples.exchange(0),
            (unsigned long long)g->cpu_texture_samples.exchange(0), (unsigned long long)g->cpu_texture_late_copies.exchange(0),
            (unsigned long long)std::exchange(g->rec_tsharp_only, 0));
        g->rec_fills = g->rec_made = g->rec_releases = g->binds_by_record = g->binds_display = g->binds_unrecorded = 0;
        log("native renderer: render-target placement: %llu in the engine's region, %llu outside; Vulkan needs more than the engine's bytes for %llu (at most %.2fx)",
            (unsigned long long)g->rec_region, (unsigned long long)g->rec_out, (unsigned long long)g->rec_over, g->rec_ratio_max);
        g->rec_region = g->rec_out = g->rec_over = 0, g->rec_ratio_max = 0;
        log("native renderer: engine target copies %llu", (unsigned long long)g->target_copies);
        g->target_copies = 0;
        log("native renderer: split low layouts reconstructed without a captured descriptor %llu",(unsigned long long)g->split_layout_guesses);
        log("native renderer: expired/invalid upload epochs %llu, missing exact resident views %llu, high-only texture uploads %llu",
            (unsigned long long)g->expired_texture_epochs,(unsigned long long)g->texture_view_mismatches,
            (unsigned long long)g->top_only_uploads);
        log("native renderer: allocation-verified full high chains uploaded %llu",(unsigned long long)g->contiguous_high_uploads);
        g->contiguous_high_uploads=0;
        g->texture_view_mismatches=g->top_only_uploads=0;
        g->split_layout_guesses=g->expired_texture_epochs=0;
        log("native renderer: texture epoch cohort splits %llu, conflicting versions in one draw %llu",
            (unsigned long long)g->texture_cohort_splits,(unsigned long long)g->texture_draw_epoch_conflicts);
        g->texture_cohort_splits=g->texture_draw_epoch_conflicts=0;
        log("native renderer: unused bound texture slots avoided %llu",(unsigned long long)g->unused_texture_slots);
        g->unused_texture_slots=0;
        {
            std::lock_guard dl(g->bindless_m);
            uint32_t live=0,peak=0,binding=0;
            for(uint32_t i=0;i<gcn::kBindlessImageBindings;++i){
                live+=g->view_slots.live(i);
                if(g->view_slots.peak(i)>peak){peak=g->view_slots.peak(i);binding=i;}
            }
            uint32_t aniso = 0;
            {
                std::shared_lock sl(g->samplers_mu);
                aniso = g->samplers_anisotropic;
            }
            log("native renderer: descriptors %u live images, busiest binding %u peak %u/%u, %u samplers (%u anisotropic, up to %.0fx) | failures: %llu view capacity, %llu view creation, %llu sampler capacity, %llu sampler creation",
                live,binding,peak,gcn::kMaxBindlessViews-1,uint32_t(g->next_sampler_id-1),aniso,double(g->ctx.max_anisotropy),
                (unsigned long long)g->view_exhausted,(unsigned long long)g->view_create_failed,
                (unsigned long long)g->sampler_exhausted,(unsigned long long)g->sampler_create_failed);
        }
        g->snap_copies = g->snap_reused = g->dma_stale = g->cpu_stale = 0;
        log("native renderer: constant buffers read in place from the game's memory: %llu 256-byte aligned, %llu 64-byte, %llu 16-byte, %llu less",
            (unsigned long long)g->cb_align_n[0].exchange(0), (unsigned long long)g->cb_align_n[1].exchange(0),
            (unsigned long long)g->cb_align_n[2].exchange(0), (unsigned long long)g->cb_align_n[3].exchange(0));
        s.unreg_tex.clear();
    }
    if (g->load_on) {
        size_t q;
        {
            std::lock_guard lk(g->load_m);
            q = g->load_q.size();
        }
        log("native renderer: loader: %llu textures and %llu buffers uploaded ahead of use, %llu moves kept, %llu already done, "
            "%llu dropped as changed again, %llu over the queue limit | %.1f ms of loader time, %zu queued",
            (unsigned long long)g->ld_tex.exchange(0), (unsigned long long)g->ld_buf.exchange(0), (unsigned long long)g->ld_moves.exchange(0),
            (unsigned long long)g->ld_skipped.exchange(0), (unsigned long long)g->ld_stale.exchange(0), (unsigned long long)g->ld_dropped.exchange(0),
            double(g->ld_ns.exchange(0)) / 1e6, q);
    }
    if (s.zpass_dumps || s.predicated)
        log("native renderer: occlusion: %llu counter dumps, %llu predicated draws%s", (unsigned long long)s.zpass_dumps,
            (unsigned long long)s.predicated, g->ctx.conditional_rendering ? "" : " (no conditional rendering: drawn)");
    s.zpass_dumps = s.predicated = 0;
    s.t_vkimg = s.t_heap = s.heap_scans = s.heap_blocks_new = 0;
    s.t_detile = s.t_fill = s.t_watch = s.t_mkimg = 0;
    s.t_tgt = s.t_tex_hit = s.t_tex_load = s.tex_checks = s.tex_unwatched = 0;
    s.t_acquire = s.t_present_call = s.t_frame_end = s.t_cache_save = 0;
    s.max_acquire = s.max_present_call = s.max_frame_end = s.max_cache_save = 0;
    s.t_pre = s.t_pipe = s.t_geo = s.t_desc = s.t_cmd = s.t_idx = s.t_pbeg = s.t_vbind = s.t_state = s.t_submit = s.t_wait = 0, s.t_frames = s.frames, s.t_draws = s.draws;
    std::string why;
    for (auto& [k, v] : s.skip) why += " " + k + "=" + std::to_string(v);
    if (!why.empty()) log("native renderer: skipped:%s", why.c_str());
    log("native renderer: shaders: %llu translated (%.1f ms; not in the cache: %llu other key, %llu new variant, %llu new code, "
        "%llu no hash), %llu from the shader cache | pipelines: %.1f ms building, %u queued",
        (unsigned long long)(s.shaders - g->shader_disk_hits), double(s.t_translate.load()) / 1e6,
        (unsigned long long)g->shader_miss_key, (unsigned long long)g->shader_miss_variant,
        (unsigned long long)g->shader_miss_code, (unsigned long long)g->shader_miss_uncacheable,
        (unsigned long long)g->shader_disk_hits, double(s.t_pipeline_build.load()) / 1e6, g->compiles_queued.load());
    log("native renderer: pipeline parts: %llu libraries (%.1f ms), %llu fast links (%.1f ms), %llu optimised (%.1f ms)",
        (unsigned long long)g->libs_built.load(), double(g->t_libs.load()) / 1e6, (unsigned long long)g->links.load(),
        double(g->t_link.load()) / 1e6, (unsigned long long)g->optimised.load(), double(g->t_optimise.load()) / 1e6);
}

}  // namespace d1::ng
