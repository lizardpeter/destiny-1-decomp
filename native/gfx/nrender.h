// The native renderer's Vulkan side: executes the draws the engine recorded through its GPU
// device layer (src/native_gfx.cpp captures them) with our own translated shaders, our own
// images and our own pipelines. No PM4, no emulated GPU.
#pragma once
#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <functional>
#include <cstdint>
#include <vector>
#include "../src/native_mapping_contract.h"
#include "native_buffer_binding.h"

namespace d1::tiling { struct Surface; }
namespace d1::ng {
extern std::atomic<uint64_t> g_queue_lock_wait_ns, g_dma_bytes;  // (statistics: slow-frame report)

constexpr int kStages = 2;  // 0 = vertex, 1 = pixel
constexpr uint8_t kTexIsTarget = 1u << 5;

// A draw's fixed-function state in Vulkan form, as the engine's state setters keep it in the device
// context (native_fixed_state.h), shared by every draw that uses it: render_state() interns it,
// Draw::state names it.
// Values that change per draw without changing the pipeline (stencil reference and masks, depth
// bias amounts, viewport) stay on the draw.
struct RenderState {
    uint8_t prim = 4;                        // engine primitive (topology; rect/quad lists expand)
    uint8_t cull = 0, front_face = 0;        // VkCullModeFlags, VkFrontFace
    uint8_t depth_bias = 0;
    uint8_t depth_test = 0, depth_write = 0, depth_compare = 0, stencil_test = 0;
    struct Face { uint8_t fail = 0, pass = 0, depth_fail = 0, compare = 0; } front, back;  // VkStencilOp / VkCompareOp
    uint8_t stencil_writes = 0;              // some op changes the stencil
    uint8_t blend = 0;                       // blending requested (targets 0-3, where the format allows)
    uint8_t color_src = 0, color_dst = 0, color_op = 0, alpha_src = 0, alpha_dst = 0, alpha_op = 0;  // VkBlendFactor / VkBlendOp
    uint8_t pad[5] = {};
    uint32_t write_mask = 0;                 // 4 bits per colour target
};
static_assert(sizeof(RenderState) == 36, "RenderState is stored in the pipeline spec file");
// The id of a state (thread-safe; ids are stable for the process).
uint32_t render_state(const RenderState& s);
const RenderState& render_state_of(uint32_t id);

struct Draw {
    // ZPass / PredOn / PredOff: command-buffer events at their place among the draws (not draws):
    // an occlusion counter dump to index_addr (ZPASS_DONE), draw predication on the query results
    // at index_addr (count bit 0: draw if visible) and its end (SET_PREDICATION)
    // Dma / WriteData: CP memory writes (DMA_DATA: src index_addr -> dst caller, count bytes,
    // prim = src_sel, index32 = dst_sel, instances = fill value; WRITE_DATA: inline_vertices -> caller),
    // done in order so draws after them read the new data
    // CopyTarget: the engine's target-to-target copy (compute_copy 0x7E05C0): color[0] is the
    // source render target, color[1] the destination, copy_rect the region.
    // Sync: one of the engine's own synchronisation calls. gpu_flush_wait (007e03a0, the console's
    // end-of-pipe wait and cache flush): everything before it visible to what follows (sync_mask 0).
    // flush_render_targets (007df6e0, a colour-cache flush of each enabled target's range) and
    // resolve_depth (007e08a0, the source depth made readable): the named targets only, color[i]
    // for sync_mask bit i, depth for bit 4.
    enum Kind : uint8_t { Indexed, Auto, Clear, ZPass, PredOn, PredOff, Dma, WriteData, Eop, CopyTarget, Sync };
    Kind kind = Auto;
    uint8_t prim = 4;           // VGT_DI_PRIM_TYPE
    uint8_t index32 = 0;
    uint32_t copy_rect[6] = {};  // CopyTarget: source x, y, width, height, destination x, y
    uint8_t clear_flags = 0;    // Clear: bits 2..5 color MRT 0..3, 0x40 depth, 0x80 stencil
    uint8_t sync_mask = 0;      // Sync: the targets named (see Kind)
    uint32_t count = 0, instances = 1;
    uint32_t first_vertex = 0;  // Auto: the first vertex (draw_quads: its place in the engine's identity index list)
    uint64_t index_addr = 0;    // Indexed: first index
    uint64_t order = 0;         // DCB write position when recorded
    uint32_t seq = 0;
    uint32_t frame = 0;         // video-out flip count when recorded
    uint64_t caller = 0;        // engine call site (diagnostics)
    // Ordered native copies optionally capture the actual host mapping lifetimes.
    MappingSpans dma_src_spans, dma_dst_spans;
    bool dma_checked = false;
    const uint8_t* vs = nullptr;  // engine vertex shader object (fetch shader size/address, Gnm VsShader at +0x14)
    const uint8_t* ps = nullptr;  // Gnm PsShader
    uint64_t shader_res[kStages] = {}; // resource epoch at native preparation (0: unregistered)
    uint32_t num_vb = 0;
    VertexStream vb[16];        // per vertex buffer API slot (vertex declaration element): address, stride, records, formats
    uint32_t tex[kStages][16][8] = {};
    uint32_t smp[kStages][16][4] = {};
    uint16_t tex_mask[kStages] = {}, smp_mask[kStages] = {};
    uint16_t active_tex_mask[kStages] = {}; // published translator mask, intersected with captured bindings
    uint16_t native_tex_ready[kStages] = {}; // registered resident views resolved during resource preparation
    uint32_t geo_captured = 0;             // native_geo slots (bit 16: index buffer) resolved at capture
    bool material_ready = false;           // shader identity, slot masks and engine texture views resolved at capture
    const uint32_t* T(int s, uint32_t i) const { return (tex_mask[s] >> (i & 15) & 1) ? tex[s][i & 15] : nullptr; }
    const uint32_t* S(int s, uint32_t i) const { return (smp_mask[s] >> (i & 15) & 1) ? smp[s][i & 15] : nullptr; }
    struct Cb { uint64_t addr; uint32_t size; } cb[kStages][16] = {};
    // Engine resources: identity id << 32 | epoch, 0 when not a registered resource.
    uint64_t tex_res[kStages][16] = {};
    // The engine texture a slot samples (engine_texture_id): its native texture's id, 0 for anything
    // else. Such a slot's T# words are not captured; its view is the texture's current one.
    uint32_t tex_native[kStages][16] = {};
    // The render target a slot samples, taken at the draw call (record_target): the image the engine
    // made the T# for (at its record's fill; the engine passes T#s on by value), bit 1 set when it
    // reads the depth target's stencil; 0 when no record's fill made this T#.
    uintptr_t tex_target[kStages][16] = {};
    struct Res { uint64_t id = 0, base = 0, size = 0, object = 0; } vres[16], ires;
    // Native geometry references are produced by the ordered preparation
    // segment, not derived from guest memory during command recording.
    // Slot 16 is the index allocation; invalid slots need not be cleared.
    struct NativeGeometry {uint64_t buffer=0,offset=0;};
    NativeGeometry native_geo[17];
    uint32_t native_geo_mask=0;
    // Resolved bindless descriptor table indices and pipeline signature words (populated once before draw):
    uint16_t tex_view[kStages][16] = {};  // bindless view_id in global descriptor table
    uint8_t tex_dk[kStages][16] = {};     // bits 0..1: TexDim, bits 2..3: tex_kind, bit 4: filterable, bit 5: kTexIsTarget
    uint16_t tex_filter_mask[kStages] = {};  // bit i = 1 if texture slot i supports linear filtering
    uint16_t smp_lin[kStages][16] = {};   // bindless sampler_id (default/linear)
    uint16_t smp_near[kStages][16] = {};  // bindless sampler_id (forced nearest for non-filterable textures)
    uint64_t tex_sig[kStages] = {};       // 4 bits per slot: (dim | kind << 2) << (slot * 4)
    uint64_t vb_sig = 0;                  // pre-mixed hash of vertex buffer strides & formats
    uint64_t pipe_base_key = 0;           // pre-mixed draw pipeline key (without target formats)
    bool samples_target = false;          // true if any active texture slot references a render target
    // registers
    uint32_t state = 0;         // RenderState id (render_state)
    uint64_t pass = 0;          // the engine pass it belongs to (one target binding, or one inherited snapshot)
    uint32_t stencil_ref = 0;   // the stencil reference, compare mask << 8, write mask << 16 (as the setters worked them out)
    float poly_offset = 0, poly_scale = 0;
    int32_t vp[4] = {};         // x, y, w, h
    float znear = 0, zfar = 1, zk = 1;
    uint32_t color[5][11] = {}; // Gnm RenderTarget (CB_COLOR_* registers + packed size)
    uint32_t color_ref[5] = {~0u, ~0u, ~0u, ~0u, ~0u};
    uint32_t depth_ref = ~0u;  // the record fill each colour target is (fill << 8 | id; ~0u: none, a display buffer)
    uint32_t depth[13] = {};    // Gnm DepthRenderTarget
    float clear_color[4] = {};
    float clear_depth = 1;
    uint8_t clear_stencil = 0;
    std::vector<uint8_t> inline_vertices;  // draw from an inline vertex buffer: V# bases are offsets into it
    // A context's live draw: the state its setters left, updated in place by each draw call and
    // recorded at the call; never queued or released (a queued draw is a copy).
    bool live = false;
};

// A window to present to (native handles; see vk::create_surface).
struct WindowHandles {
    enum Type { kNone, kWin32, kXlib } type = kNone;
    void* display = nullptr;  // HINSTANCE / Display*
    uint64_t window = 0;      // HWND / X11 Window
};

struct Options {
    const char* frames_dir = nullptr;  // write the flipped image as <dir>/f<N>.ppm
    bool no_cull = false;
    bool dump_targets = false;         // with each written frame, every render target the frame used
    bool (*window_handles)(WindowHandles& out) = nullptr;
    void (*window_size)(uint32_t& w, uint32_t& h) = nullptr;
    const char* present_mode = "Immediate";  // "Fifo", "Mailbox" or "Immediate"
    uint32_t frames_in_flight = 2;           // frames the CPU may record ahead of the GPU
    const char* pipeline_cache = nullptr;    // file for the Vulkan pipeline cache (kept between runs)
    uint64_t (*res_current)(uint64_t obj) = nullptr;
    // Optional original-layout differential diagnostics; never supplies production layout.
    void (*compare_layout)(const uint32_t* descriptor,const tiling::Surface& native_layout) = nullptr;
};

bool init(const Options& opt);
bool active();
// The game's constant memory: the command-buffer arena its device contexts allocate constants from, in
// kConstChunk chunks. On the console the GPU reads it where the engine writes it; here shaders read a copy
// of the same size in GPU memory (device-local, written by the CPU), at the same offsets: the ranges each
// recording's draws bind are copied there when it is submitted, after the engine's last write. Returns the
// bytes covered from base (at most size; limited by the GPU's storage-buffer range), 0 on failure.
constexpr uint64_t kConstChunk = 256 << 10;
uint64_t constant_memory(void* base, uint64_t size);
// Recording serials: memory a list used, dropped at record_serial(), may be reused once
// records_done(that serial) — every recording made up to then has completed on the GPU.
uint64_t record_serial();
// The alignment a constant-buffer binding needs on this GPU (minUniformBufferOffsetAlignment, at least 16): the
// device contexts align their constant allocations to it, so the GPU binds them where they are.
uint32_t constant_alignment();
bool records_done(uint64_t serial);

constexpr uint8_t kEopLabel = 0xE0;  // Draw::prim of a WriteData that is an end-of-pipe label
// A list recorded as the engine builds it (renderer step 2): recording_add records items into the list's
// own command buffer (called at each target binding and at the list's end), recording_end ends it and
// returns its submission handle (false: nothing recorded), recording_abort drops it unsubmitted.
struct ListRecording;
ListRecording* recording_new();
bool recording_add(ListRecording* list, Draw* const* items, size_t count);
// A draw that needs nothing shared to be recorded: its material resolved, every texture it samples
// an engine texture with a native view, every buffer it reads a native buffer already.
bool draw_self_contained(const Draw* draw);
// A draw whose only reads that are not native objects are textures that are not engine resources
// (the game's render targets, mostly): recorded at its call when this thread already knows them.
bool draw_samples_targets_only(const Draw* draw);
// One draw recorded at its call (the caller keeps no record of it afterwards): into the list's open
// render pass when its targets match and it needs no lock; a self-contained draw otherwise as
// recording_add does. Returns false (nothing recorded) for a draw that is not self-contained and
// cannot be recorded that way: it waits for the list's next run.
bool recording_draw(ListRecording* list, Draw* draw, bool self_contained);
bool recording_end(ListRecording* list, uint32_t& handle);
void recording_abort(ListRecording* list);
// GPU memory copies and data writes of a recorded list, applied at its submission, in its order.
void apply_memory_writes(Draw* const* items, size_t count);
void submit_recorded(const std::vector<uint32_t>& handles);
// The engine bound a texture (resource types 1-3), moved its memory, or changed its resident
// mips; its descriptor at `obj` is current. The renderer owns one image per texture object.
// Engine textures (resource types 1-3) are native textures; the engine object carries the id
// (native/gfx/nrender.cpp, "Engine textures"). The engine's resource events, with its publication
// gate held: bind (address: the memory the asset was loaded into), repoint (the bytes moved), the
// resident mips (low chain at low, or every mip at high).
void engine_texture_bind(void* obj, uint32_t handle, uint64_t address, bool repoint);
void engine_texture_mips(void* obj, uint32_t handle, uint64_t low, uint64_t high);
// the engine's residency query (0x7D5520): every mip bound
bool engine_texture_resident(const void* obj);
// a package's pool was released (with the publication gate held): its textures end
void engine_textures_released(uint32_t pool);
// The native texture an engine texture object carries, 0 for any other object (render targets'
// T#s, the engine's static and dynamic textures).
inline uint32_t engine_texture_id(const void* obj) {
    uint32_t w[2];
    std::memcpy(w, obj, 8);
    return (w[1] & 0xFF) == 0xD1 ? w[0] : 0;
}
// The engine's texture builder (007d4e20) composed mips first_level..first_level+levels-1 of the texture
// in linear 4x4 blocks, mip after mip, each engine_texture_build_mip_bytes long (rows of whole blocks,
// the texture's width): they become the native texture's contents (with the publication gate held).
void engine_texture_built(void* obj, uint32_t handle, const uint8_t* blocks, uint32_t first_level, uint32_t levels);
inline uint64_t engine_texture_build_mip_bytes(uint32_t block_bytes, uint32_t width, uint32_t height, uint32_t level) {
    const uint64_t bw = std::max(1u, ((width >> level) + 3) / 4), bh = std::max(1u, ((height >> level) + 3) / 4);
    return bw * bh * block_bytes;
}
// The texture's size (its native texture made now if it has none, with the publication gate held).
bool engine_texture_size(void* obj, uint32_t handle, uint32_t* width, uint32_t* height);
// That texture's current view: id | (dim | kind << 2) << 32 | filterable << 40 | 1 << 41 (0: none)
uint64_t engine_texture_view(uint32_t id);
// Called on the engine thread that captured the draw: resolves the draw's shader identities, the texture
// slots its shaders read and the native views of its engine textures, so recording does not repeat it.
// `parts` limits it to what changed since the draw's last resolution (a context's live draw):
// shader identities and textures, the vertex streams' buffers, the index buffer.
enum : unsigned { kMaterialTextures = 1, kMaterialVertices = 2, kMaterialIndex = 4, kMaterialAll = 7 };
void resolve_material(Draw* d, unsigned parts = kMaterialAll);
// Changes whenever a result resolve_material produced may have changed (a texture's image or
// mips, a shader's published texture slots, a buffer's native allocation).
uint64_t material_generation();
// An engine buffer's bytes for its native allocation: at its bind (kept across moves, which do not change
// them) or, written true, when the engine has written new contents (a new allocation with them; draws
// recorded before keep the old one).
// The engine bound a vertex or index buffer (handle) to memory holding its bytes: its native buffer, named
// by the engine's handle.
void native_buffer_event(uint32_t handle, uint64_t obj, uint64_t res, uint64_t base, uint64_t size, bool index);
// a package's pool was released: its buffers end
void engine_buffers_released(uint32_t pool);
// The engine bound a shader resource (type 9 vertex shader, type 8 pixel shader) to the memory its program
// was loaded into: the native shader takes its description and program once, and the object carries its id.
void engine_shader_bound(void* obj, uint32_t handle, uint64_t address, bool vs);
void engine_shaders_pool_released(uint32_t pool);
bool engine_shader_carried(const void* obj, bool vs);  // (the object carries a native shader)
// The engine built a shader from a binary embedded in the executable (its header in obj; the program and a
// vertex shader's fetch program where the engine has them): the native shader takes them, the object its id.
void engine_shader_built(void* obj, bool vs, const void* code, uint32_t code_bytes, const void* fetch, uint32_t fetch_bytes);
// Memory for an engine-written vertex buffer (vertex_buffer_lock's kind), mapped for good and read by the GPU in
// place: new at the buffer's creation and at each lock, the previous allocation retiring once the GPU is done.
// nullptr when none is left (a logged blocker) or there is no renderer.
void* dynamic_buffer_memory(uint64_t obj, uint64_t bytes);
// Exact native geometry source ownership, called under the resource capture gate.
// Ahead of time: translate a shader the caller read from the packages (an engine object in the caller's memory,
// valid for the call) and compile its pipeline library. Thread-safe.
void precompile_shader(const uint8_t* obj, bool vs);
void cpu_wrote(uint64_t addr, uint64_t size);
// An engine function wrote a texture's memory (T#): its image is copied at that write.
void texture_written(const uint32_t* tsharp);
uint64_t texture_source_writes();  // (statistics, since the last call)
// The engine filled a render-target record (its render target or its T#) / is releasing it:
// the renderer owns the record's image from the fill (made before any draw uses it).
void target_record_filled(const uint32_t* record, uint32_t format);
// The target a T# reads (see Draw::tex_target): the image its record's fill made it for; lock-free.
// The image a render-target record's T# (or a copy of it) reads: the T# carries the record's id.
uintptr_t record_target(const uint32_t* tsharp);
// The current fill of render-target record id (fill << 8 | id), ~0u for none; and of the record a
// colour block pointer is inside the record table at (the engine passes its records' blocks by pointer).
uint32_t record_fill_ref(uint32_t id);
// A record fill as the engine's fields carry it (fill << 8 | id); a plain id or 0: ~0u.
inline uint32_t record_fill_of(uint32_t v) { return v >= 0x100 && (v & 0xFF) < 0x60 ? v : ~0u; }
uint32_t record_block_ref(const void* block);
// Changes whenever a record's image changes (what record_target returns may change).
uint64_t record_target_generation();
void target_record_released(const uint32_t* record);
void discard_recorded(uint32_t handle);
void after_gpu(std::function<void()> fn);
void flip(uint64_t addr, uint32_t width, uint32_t height, uint64_t frame, bool dump);
// The display buffers sceVideoOutRegisterBuffers declared (the targets a flip shows).
void display_buffers(int start, const uint64_t* bases, int n);
void print_stats();
void request_passlog(uint32_t frames);
uint64_t presented_frames();
struct Counters {
    uint64_t pipelines, shaders, textures, tex_bytes, draws;
    uint64_t translate_ns, pipeline_ns, texture_ns;  // CPU time translating shaders, building pipelines, loading textures
};
Counters counters();
const char* gpu_name();

uint32_t debug_toggles();
void flip_debug_toggle(int bit);
const char* debug_toggle_text();

}  // namespace d1::ng
