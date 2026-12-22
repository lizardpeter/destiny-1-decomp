// The native renderer's Vulkan side: executes the draws the engine recorded through its GPU
// device layer (src/native_gfx.cpp captures them) with our own translated shaders, our own
// images and our own pipelines. No PM4, no emulated GPU.
#pragma once
#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <functional>
#include "../src/device_lists.h"
#include <cstdint>
#include <vector>
#include "../src/native_mapping_contract.h"
#include "native_buffer_binding.h"

namespace d1::tiling { struct Surface; }
namespace d1::ng {
extern std::atomic<uint64_t> g_queue_lock_wait_ns;  // (statistics: slow-frame report)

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
    // A context's draw (Indexed, Auto) or clear: the state its setters left, updated in place by each
    // draw call and recorded at the call (one per device context; never queued).
    enum Kind : uint8_t { Indexed, Auto, Clear };
    Kind kind = Auto;
    uint8_t prim = 4;           // VGT_DI_PRIM_TYPE
    uint8_t index32 = 0;
    uint8_t clear_flags = 0;    // Clear: bits 2..5 color MRT 0..3, 0x40 depth, 0x80 stencil
    uint32_t count = 0, instances = 1;
    uint32_t first_vertex = 0;  // Auto: the first vertex (draw_quads: its place in the engine's identity index list)
    uint64_t index_addr = 0;    // Indexed: first index
    uint64_t caller = 0;        // engine call site (diagnostics)
    const uint8_t* vs = nullptr;  // engine vertex shader object (fetch shader size/address, Gnm VsShader at +0x14)
    const uint8_t* ps = nullptr;  // Gnm PsShader
    uint64_t shader_res[kStages] = {}; // resource epoch at native preparation (0: unregistered)
    VertexStream vb[16];        // per vertex buffer API slot (vertex declaration element): address, stride, records, formats
    uint16_t tex_mask[kStages] = {}, smp_mask[kStages] = {};
    uint16_t active_tex_mask[kStages] = {}; // published translator mask, intersected with captured bindings
    uint16_t native_tex_ready[kStages] = {}; // registered resident views resolved during resource preparation
    uint32_t geo_captured = 0;             // native_geo slots (bit 16: index buffer) resolved at capture
    struct Cb { uint64_t addr; uint32_t size; } cb[kStages][16] = {};
    // Engine resources: identity id << 32 | epoch, 0 when not a registered resource.
    uint64_t tex_res[kStages][16] = {};
    // The engine texture a slot samples (nb::ContextState::tex_id): its native texture's id, 0 for anything
    // else. Such a slot's T# words are not captured; its view is the texture's current one.
    uint32_t tex_native[kStages][16] = {};
    // The render target a slot samples: the fill its setter named (nb::ContextState::tex_ref; kNoFill:
    // none), how that fill's T# reads it (nb::view), and the image the fill made, taken at the draw
    // call (bit 1 set when it reads the depth target's stencil; 0: none, or not made yet). Such a slot's
    // T# words are not captured.
    uint32_t tex_ref[kStages][16], tex_rtv[kStages][16] = {};
    uintptr_t tex_target[kStages][16] = {};
    // (native: the reference the engine object holds to its native buffer)
    struct Res { uint64_t id = 0, base = 0, size = 0, object = 0; uint32_t native = 0; } vres[16], ires;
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
    // registers
    uint32_t state = 0;         // RenderState id (render_state)
    uint64_t pass = 0;          // the engine pass it belongs to (one target binding, or one inherited snapshot)
    uint32_t stencil_ref = 0;   // the stencil reference, compare mask << 8, write mask << 16 (as the setters worked them out)
    float poly_offset = 0, poly_scale = 0;
    int32_t vp[4] = {};         // x, y, w, h
    float znear = 0, zfar = 1, zk = 1;
    // The targets: the record fill each colour target and the depth target is (fill << 8 | id, with the
    // colour slice in bits nb::kSliceShift..; kNoFill: none), as the device's setters named them.
    uint32_t color_ref[5] = {~0u, ~0u, ~0u, ~0u, ~0u};
    uint32_t depth_ref = ~0u;
    float clear_color[4] = {};
    float clear_depth = 1;
    uint8_t clear_stencil = 0;
    std::vector<uint8_t> inline_vertices;  // draw from an inline vertex buffer: V# bases are offsets into it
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

// A list recorded as the engine builds it (renderer step 2): recording_add records items into the list's
// own command buffer (called at each target binding and at the list's end), recording_end ends it and
// returns its submission handle (false: nothing recorded), recording_abort drops it unsubmitted.
struct ListRecording;
ListRecording* recording_new();
bool recording_add(ListRecording* list, Draw* item);
// The list's items that are not draws, recorded at their call (Renderer::recording_sync and the others)
void recording_open(ListRecording* list);  // (a list of memory writes only: its submission slot)
void recording_sync(ListRecording* list, const uint32_t* refs, uint8_t mask);
void recording_targets(ListRecording* list, const uint32_t* color_refs, uint32_t depth_ref);  // (their pass begins at the first draw or clear)
// The engine's setters work their part of a context's state out at their call (Draw: what they set) and name it
// here; the next draw that reads it puts it on the command buffer, once (Renderer::emit).
enum : unsigned { kBindShaders = 1, kBindStreams = 2, kBindIndex = 4, kBindConstants = 8, kBindTextures = 16,
                  kBindFixed = 32, kBindViewport = 64, kBindAll = 127 };
// slots: the part's slots the setter changed (streams: elements; constants: bit stage * 16 + slot).
void recording_bind(ListRecording* list, unsigned what, uint32_t slots = ~0u);
void recording_clear(ListRecording* list, const Draw* clear);  // (into that pass, at its call)
void recording_copy(ListRecording* list, uint32_t src, uint32_t dst, const uint32_t* rect);  // (rect null: the whole target)
void recording_read_back(ListRecording* list, uint32_t src, uint64_t memory, uint32_t pitch);
void recording_zpass(ListRecording* list, uint64_t dest);
void recording_predicate(ListRecording* list, uint64_t base, bool visible);  // (base 0: the predicate's end)
// One draw recorded at its call into the list's open render pass, without the lock, when its targets
// are the pass's and everything it reads is a native object this thread can name (engine textures
// and buffers, render targets already resolved, none an attachment of the pass). False: nothing
// recorded; recording_add records it.
bool recording_draw(ListRecording* list, Draw* draw);
bool recording_end(ListRecording* list, uint32_t& handle);
void recording_abort(ListRecording* list);
// GPU memory copies and data writes of a recorded list, applied at its submission, in its order.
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
void engine_textures_released(uint32_t pool, const void* made = nullptr);  // (made: that one texture instead, its object freed)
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
void resolve_material(Draw* d, unsigned parts = kMaterialAll, uint32_t slots = ~0u);
// Changes whenever a result resolve_material produced may have changed (a texture's image or
// mips, a shader's published texture slots, a buffer's native allocation).
uint64_t material_generation();
// An engine buffer's bytes for its native allocation: at its bind (kept across moves, which do not change
// them) or, written true, when the engine has written new contents (a new allocation with them; draws
// recorded before keep the old one).
// The engine bound a vertex or index buffer (handle) to memory holding its bytes: its native buffer, named
// by the engine's handle.
// An engine vertex or index buffer bound (repoint: moved): its native buffer, whose reference the object
// keeps (returned).
uint32_t engine_buffer_bind(uint32_t ref, uint64_t object, uint32_t handle, uint64_t base, uint64_t size, bool repoint);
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
void* dynamic_buffer_memory(uint64_t object, uint32_t& ref, uint64_t bytes);
void buffer_free(uint32_t ref, uint64_t object);  // (the engine freed the object)
// Exact native geometry source ownership, called under the resource capture gate.
// Ahead of time: translate a shader the caller read from the packages (an engine object in the caller's memory,
// valid for the call) and compile its pipeline library. Thread-safe.
void precompile_shader(const uint8_t* obj, bool vs);
// The engine's CPU wrote a dynamic texture (a render-target record with no target): the image of the record's
// fill takes the rows at that write.
void target_written(uint32_t id, const uint8_t* rows, uint32_t pitch);
uint64_t texture_source_writes();  // (statistics, since the last call)
// The engine filled a render-target record's target / what its users sample (device_lists.h): the fill's reference.
uint32_t target_filled(const NativeTargetFill& t);
uint32_t target_view(const NativeTargetFill& t, NativeTargetSource source);
// The native samplers an engine sampler descriptor is (backend/samplers.h): lin | near << 16; 0: none.
uint32_t engine_sampler(uint32_t* ssharp);

void discard_recorded(uint32_t handle);
void after_gpu(std::function<void()> fn);
void flip(uint64_t addr, uint32_t width, uint32_t height, uint64_t frame, bool dump);
// The display buffers sceVideoOutRegisterBuffers declared (the targets a flip shows).
// The engine put display buffer `index` (w x h) in record 1: a fill of record 1 with that buffer's image.
uint32_t display_record(uint32_t index, uint32_t w, uint32_t h);
void print_stats();
// The exponent the presented frame's colours are raised to (1: as they are); from any thread.
void set_display_gamma(float gamma);
// The last submission so far (after flip: the frame's), and the wait until the GPU has finished it, which takes no
// lock (frame_latency.cpp).
uint64_t last_frame_serial();
bool wait_frame_serial(uint64_t serial);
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
