// The native renderer's Vulkan side: executes the draws the engine recorded through its GPU
// device layer (src/native_gfx.cpp hands them over) with our own translated shaders, our own
// images and our own pipelines. No PM4, no emulated GPU.
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <functional>
#include <memory>
#include "../src/device_lists.h"
#include <vector>
#include "../src/native_fixed_state.h"
#include "../src/native_mapping_contract.h"
#include "backend/buffer_binding.h"

namespace d1::tiling { struct Surface; }
namespace d1::ng {
extern std::atomic<uint64_t> g_queue_lock_wait_ns;  // (statistics: slow-frame report)

constexpr int kStages = 2;  // 0 = vertex, 1 = pixel

// The flashing test (this branch only): F8 takes the next. One thing done the slow, safe way at a time.
// (Everything: the eight of the first round at once, which are the ones after Count)
enum class Test : int { Off, Everything, DepthAlways, PlainFilter, NoStencil, Count, ConstantsCopied, NoLatch, OneAtATime, FullBarriers, WholeState, LinkedPipelines, CopiedReads, PlainClears };
inline std::atomic<int> g_test{std::getenv("D1_FLASH_TEST") ? std::atoi(std::getenv("D1_FLASH_TEST")) : 0};
inline bool testing(Test t) { const int now = g_test.load(std::memory_order_relaxed); return now == int(t) || (now == int(Test::Everything) && t > Test::Count); }

// A draw's fixed-function state, in no graphics API's numbers (vk/draw_state.h has Vulkan's), as the engine's state setters keep it in the device
// context (native_fixed_state.h), shared by every draw that uses it: render_state() interns it,
// Bound::state names it.
// Values that change per draw without changing the pipeline (stencil reference and masks, viewport) stay beside it.
struct RenderState {
    uint8_t prim = 4;                        // engine primitive (topology; rect/quad lists expand)
    uint8_t cull_front = 0, cull_back = 0, depth_bias = 0;
    uint8_t depth_test = 0, depth_write = 0, stencil_test = 0;
    Compare depth_compare{};
    StencilFace front, back;
    uint8_t stencil_writes = 0;              // some op changes the stencil
    uint8_t blend = 0;                       // blending requested (targets 0-3, where the format allows)
    BlendFactor color_src{}, color_dst{}, alpha_src{}, alpha_dst{};
    BlendOp color_op{}, alpha_op{};
    uint8_t depth_bounds = 0;                // drawn only where the depth already there is within Bound::depth_bounds
    uint8_t pad[3] = {};                     // (up to write_mask: no byte may be left unset, states are told apart by their bytes)
    uint32_t write_mask = 0;                 // 4 bits per colour target
};
static_assert(sizeof(RenderState) == 28 && std::has_unique_object_representations_v<RenderState>, "stored and compared as bytes");
// The id of a state (thread-safe; ids are stable for the process).
uint32_t render_state(const RenderState& s);
const RenderState& render_state_of(uint32_t id);

// What a device context has bound: the state its setters set, in native form, kept from one draw to the next and
// worked out by each setter for its own part (native_gfx.cpp, bind). A draw or a clear reads it and adds only what
// is its call's own (DrawCall; a clear's mask and values). Nothing here is a copy made for a draw.
struct Bound {
    const uint8_t* vs = nullptr;  // the engine's shader objects
    const uint8_t* ps = nullptr;
    uint64_t shader_res[kStages] = {};  // (the programs they hold: engine_shader_key; 0: unregistered)
    uint8_t prim = 4;             // the primitive the fixed state was worked out for (the last draw's)
    uint32_t state = 0;           // RenderState id (render_state)
    uint32_t stencil_ref = 0;     // the stencil reference, compare mask << 8, write mask << 16
    float poly_offset = 0, poly_scale = 0;
    float depth_bounds[2] = {0, 1};  // min, max (RenderState::depth_bounds)
    int32_t vp[4] = {};           // x, y, w, h
    float znear = 0, zfar = 1, zk = 1;
    // The vertex streams, one per element of the bound layout, and the index buffer: each the native buffer its
    // engine object names (ref) and, once that is uploaded (bit in ready; 16: the index buffer), where it is.
    VertexStream vb[16];
    struct Index { BufferUse buffer; uint32_t count = 0; bool wide = false; } index;
    uint32_t ready = 0;
    uint64_t vb_sig = 0;          // the streams' strides and formats (part of a pipeline's key)
    struct Cb { uint64_t addr; uint32_t size; } cb[kStages][16] = {};
    // Per texture slot: an engine texture (its native texture's id), or the render target's fill its setter named
    // (nb::ContextState's kNoFill: none), how that fill is read (nb::view) and its image (bit 1: its stencil).
    uint16_t tex_mask[kStages] = {};          // slots bound
    uint16_t active_tex_mask[kStages] = {};   // bound and read by the shader
    uint16_t native_tex_ready[kStages] = {};  // of those, engine textures
    uint32_t tex_native[kStages][16] = {};
    uint32_t tex_ref[kStages][16], tex_rtv[kStages][16] = {};
    uintptr_t tex_target[kStages][16] = {};
    uint16_t tex_view[kStages][16] = {};      // the view's index in the bindless table
    uint8_t tex_dk[kStages][16] = {};         // bits 0..1: TexDim, 2..3: tex_kind
    uint16_t tex_filter_mask[kStages] = {};   // slots whose view supports linear filtering
    uint64_t tex_sig[kStages] = {};           // tex_dk, 4 bits per slot (part of a pipeline's key)
    uint16_t smp_lin[kStages][16] = {};       // bindless sampler ids: as set, and forced to nearest filtering
    uint16_t smp_near[kStages][16] = {};
    // The targets: the record fill each is (fill << 8 | id, a colour slice in bits nb::kSliceShift..; ~0u: none).
    uint32_t color_ref[5] = {~0u, ~0u, ~0u, ~0u, ~0u};
    uint32_t depth_ref = ~0u;
};
// What a draw call says itself. first: its first vertex, or its first entry in the bound index buffer (indexed).
// inline_data: its own vertices, in place of the bound streams (whose offsets are then into them).
struct DrawCall {
    uint32_t count = 0, instances = 1, first = 0;
    bool indexed = false;
    const uint8_t* inline_data = nullptr;
    uint32_t inline_bytes = 0;
    uint64_t caller = 0;  // the engine's call site (diagnostics)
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
    void (*window_size)(uint32_t& w, uint32_t& h) = nullptr;  // (its present mode and display: backend/window_chain.h)
    uint32_t frames_in_flight = 2;           // frames the CPU may record ahead of the GPU
    const char* pipeline_cache = nullptr;    // file for the Vulkan pipeline cache (kept between runs)
};

bool init(const Options& opt);
bool active();
// The game's constant memory: what its device contexts allocate constants from, in kConstChunk chunks. The CPU writes it
// and draws read it where it is; it is the graphics driver's memory, at an address of its choice (null: none, logged).
constexpr uint64_t kConstChunk = 256 << 10;
uint8_t* constant_memory(uint64_t size);
// Recording serials: memory a list used, dropped at record_serial(), may be reused once
// records_done(that serial) — every recording made up to then has completed on the GPU.
uint64_t record_serial();
// The alignment a constant-buffer binding needs on this GPU (minUniformBufferOffsetAlignment, at least 16): the
// device contexts align their constant allocations to it, so the GPU binds them where they are.
uint32_t constant_alignment();
bool records_done(uint64_t serial);

// A list recorded as the engine builds it, each item at its call, into the list's own command buffer.
// recording_end ends it and returns its submission handle (false: nothing recorded), recording_abort drops it.
struct ListRecording;
ListRecording* recording_new();
void recording_open(ListRecording* list);  // (a list of memory writes only: its submission slot)
void recording_sync(ListRecording* list, const uint32_t* refs, uint8_t mask);
void recording_targets(ListRecording* list, const uint32_t* color_refs, uint32_t depth_ref);  // (their pass begins at the first draw or clear)
// The engine's setters work their part of a context's state out at their call (Bound) and name it
// here; the next draw that reads it puts it on the command buffer, once (Renderer::emit).
enum : unsigned { kBindShaders = 1, kBindStreams = 2, kBindIndex = 4, kBindConstants = 8, kBindTextures = 16,
                  kBindFixed = 32, kBindViewport = 64, kBindAll = 127 };
// slots: the part's slots the setter changed (streams: elements; constants: bit stage * 16 + slot).
void recording_bind(ListRecording* list, unsigned what, uint32_t slots = ~0u);
// A clear of the targets mask names (bits 2..5 colour 0..3, 0x40 depth, 0x80 stencil), into their pass.
void recording_clear(ListRecording* list, const Bound& bound, uint32_t mask, const NativeClearValues& values);
void recording_copy(ListRecording* list, uint32_t src, uint32_t dst, const uint32_t* rect);  // (rect null: the whole target)
void recording_read_back(ListRecording* list, uint32_t src, uint64_t memory, uint32_t pitch);
void recording_zpass(ListRecording* list, uint64_t dest);
void recording_predicate(ListRecording* list, uint64_t base, bool visible);  // (base 0: the predicate's end)
// A draw, into the render pass of its targets. Without the renderer's lock when everything it reads is a native
// object already; one that reads an attachment of its pass, or a buffer not uploaded yet, takes it.
void recording_draw(ListRecording* list, Bound& bound, const DrawCall& call);
bool recording_end(ListRecording* list, uint32_t& handle);
void recording_abort(ListRecording* list);
// GPU memory copies and data writes of a recorded list, applied at its submission, in its order.
void submit_recorded(const std::vector<uint32_t>& handles);
// The engine bound a texture (resource types 1-3), moved its memory, or changed its resident
// mips; its descriptor at `obj` is current. The renderer owns one image per texture object.
// Engine textures (resource types 1-3) are native textures; the engine object carries the id
// (native/gfx/renderer/textures.cpp). The engine's resource events, with its publication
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
uint64_t texture_bytes(uint32_t format, uint32_t width, uint32_t height, uint32_t mips);  // (native_texture_bytes)
// The texture's size (its native texture made now if it has none, with the publication gate held).
bool engine_texture_size(void* obj, uint32_t handle, uint32_t* width, uint32_t* height);
// Works out, on the engine's thread, the shaders a context has bound, the texture slots they read and those slots'
// native views, and where its vertex and index buffers are. `parts` limits it to what changed:
// shader identities and textures, the vertex streams' buffers, the index buffer.
enum : unsigned { kMaterialTextures = 1, kMaterialVertices = 2, kMaterialIndex = 4, kMaterialFormats = 8, kMaterialAll = 15 };
void resolve_material(Bound& d, unsigned parts = kMaterialAll, uint32_t slots = ~0u);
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
uint32_t engine_buffer_bind(uint32_t ref, uint64_t object, uint32_t handle, uint64_t base, uint64_t size);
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
// Before the game starts: converts shaders the caller read from the packages (engine objects in the caller's memory)
// into the shader library, in every variant their code can be drawn with. One converter per thread; what it made is
// in the library when it goes. convert: how many were made (0: all there already), -1 for an unusable program.
class ShaderConverter {
public:
    ShaderConverter();
    ~ShaderConverter();
    int convert(const uint8_t* obj, bool vs);

private:
    struct Out;
    std::unique_ptr<Out> out_;
};
void shader_library_state(uint64_t& shaders, uint64_t& bytes);
// Then, while it runs: the driver's code for one part of the library (0, 1, ... until false), into the pipeline
// cache. Any thread.
bool precompile_shaders(uint32_t part, std::atomic<uint32_t>& done);
// The engine's CPU wrote a dynamic texture (a render-target record with no target): the image of the record's
// fill takes the rows at that write.
void target_written(uint32_t id, const uint8_t* rows, uint32_t pitch);
uint64_t texture_source_writes();  // (statistics, since the last call)
// The engine filled a render-target record's target / what its users sample (device_lists.h): the fill's reference.
uint32_t target_filled(const NativeTargetFill& t);
uint32_t target_view(const NativeTargetFill& t, NativeTargetSource source);
// A sampler tag loaded: its native samplers made, and named where its descriptor was (backend/samplers.h).
void sampler_loaded(void* descriptor);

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
struct Counters {
    uint64_t pipelines, shaders, textures, tex_bytes, draws;
    uint64_t translate_ns, pipeline_ns, texture_ns;  // CPU time translating shaders, building pipelines, loading textures
};
Counters counters();
const char* gpu_name();

}  // namespace d1::ng
