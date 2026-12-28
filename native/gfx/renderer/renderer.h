// The Vulkan renderer, inside: what its parts share. The game calls it through ../render_api.h.
//
// Frame: the engine records its command lists on its own threads; each call is recorded as Vulkan commands at
// once, into the list's command buffer (lists.cpp, draws.cpp, passes.cpp). The queue thread submits them in the
// engine's order (submission.cpp), at most `frames_in_flight` frames ahead of the GPU, and the frame is shown
// (present.cpp). What must wait for what is backend/render_sync.h's to say; images stay in the GENERAL layout.
//
// Data: textures, buffers, shaders and render targets are native objects the engine's resource calls make and end
// (textures.cpp, buffers.cpp, shaders.cpp, targets.cpp). Constants are read where the engine writes them (device.cpp).
// Uploads go through a ring of host-visible memory, used again once the GPU is done with it (uploads.cpp).
//
// Locks: Renderer::m for shared state; a list's own state (Recorder, ListRecording) belongs to its thread.
#pragma once
#include "../render_api.h"
#include "../../src/host_memory.h"
#include "../assets/texture_asset.h"
#include "../backend/camera_latch.h"
#include "../backend/descriptors.h"
#include "../backend/displays.h"
#include "../backend/dynamic_state.h"
#include "../backend/engine_shaders.h"
#include "../backend/gpu_memory.h"
#include "../backend/constant_sets.h"
#include "../backend/images.h"
#include "../backend/low_latency.h"
#include "../backend/render_sync.h"
#include "../backend/render_targets.h"
#include "../backend/samplers.h"
#include "../backend/shader_library.h"
#include "../backend/window_chain.h"
#include "../content_hash.h"
#include "../backend/display_output.h"
#include "../formats.h"
#include "../gcn.h"
#include "../backend/descriptor_slots.h"
#include "../backend/memory_policy.h"
#include "../backend/resource_objects.h"
#include "../backend/resource_gate.h"
#include "../backend/shader_slots.h"
#include "../backend/staging_pages.h"
#include "../backend/query_reduce.h"
#include "../recompile.h"
#include "../assets/tiling.h"
#include "../vk/vk.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <zstd.h>

namespace d1 {
void log(const char* fmt, ...);
}

namespace d1::ng {
using namespace d1::vk;

inline std::atomic<float> g_display_gamma{1.0f};  // (set_display_gamma)
inline uint64_t now_ns() {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count());
}

// (engine shaders are the native backend's: backend/engine_shaders.h)
using nb::GnmShader; using nb::rd32; using nb::parse_shader; using nb::fixed_semantics;
using nb::kSemanticBase; using nb::kSemanticCount; using nb::engine_shader; using nb::engine_shader_key;
using nb::engine_shader_desc; using nb::engine_shader_register; using nb::engine_shader_bind;
using nb::engine_shaders_released; using nb::ShaderVariant;

inline gcn::TexDim tex_dim(uint32_t type) {
    switch (type) {
    case 10: return gcn::TexDim::Tex3D;
    case 11: return gcn::TexDim::Cube;
    case 12: case 13: return gcn::TexDim::Tex2DArray;
    default: return gcn::TexDim::Tex2D;
    }
}
inline gcn::TexDim shader_dim(VkImageViewType shape) {
    return shape == VK_IMAGE_VIEW_TYPE_3D ? gcn::TexDim::Tex3D : shape == VK_IMAGE_VIEW_TYPE_CUBE ? gcn::TexDim::Cube
         : shape == VK_IMAGE_VIEW_TYPE_2D_ARRAY ? gcn::TexDim::Tex2DArray : gcn::TexDim::Tex2D;
}
inline VkImageViewType view_type(gcn::TexDim d) {
    switch (d) {
    case gcn::TexDim::Tex3D: return VK_IMAGE_VIEW_TYPE_3D;
    case gcn::TexDim::Cube: return VK_IMAGE_VIEW_TYPE_CUBE;
    case gcn::TexDim::Tex2DArray: return VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    default: return VK_IMAGE_VIEW_TYPE_2D;
    }
}

using nb::Alloc;  // (device memory suballocation: backend/gpu_memory.h)

using nb::ViewHandle; using nb::is_int_format; using nb::is_sint_format;

// A native image (backend/images.h) and what the renderer keeps about it.
struct Image : nb::Image {
    uint32_t swap = 0;  // render target COMP_SWAP
    uint64_t base = 0;
    std::atomic<uint64_t> last_used{0};  // (latest submission that used it; recording threads raise it)
    std::atomic<uint64_t> last_frame{0};  // st.frames when last used (frame-based eviction horizon)
};

struct Shader {
    VkShaderModule module = VK_NULL_HANDLE;
    VkShaderModule rect_gs = VK_NULL_HANDLE;
    gcn::Result res;
    bool ok = false;
    uint64_t key = 0;  // its key in Renderer::shaders
};

// alignas: what a draw reads of its pipeline, first and together (two cache lines, not one here and four in its shaders).
struct alignas(64) Pipeline {
    // Built on a compile thread (pipeline_resolve queues it): draws use it once `ready` is set.
    enum : uint8_t { Pending, Ready, Failed };
    std::atomic<uint8_t> status{Pending};
    // the fast-linked pipeline, replaced by the link-time-optimised one once that is built (both stay alive)
    std::atomic<VkPipeline> pipeline{VK_NULL_HANDLE};
    bool ready() const { return status.load(std::memory_order_acquire) == Ready; }
    uint32_t cb_read = 0;       // constant bindings its shaders read (bit stage * 16 + slot)
    uint32_t words_read = 0;    // slot words they read: a texture's or a sampler's slot (the same bits)
    uint16_t vertex_slots = 0;
    bool branchy = false;       // (its pixel shader branches: statistics)
    uint16_t sampler_textures[32] = {};  // per word: the texture slots of its stage its sampler reads
    void read_shaders();
    // Whoever claims a pending pipeline builds it: a compile thread (warm-up, ahead of the draws) or the
    // draw that needs it now, which never waits for the queue. `job` is the create call (Renderer::PipelineJob).
    std::atomic<bool> claimed{false};
    std::shared_ptr<void> job;
    Shader* vs = nullptr;
    Shader* ps = nullptr;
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
             shaders = 0, bad_shaders = 0, ring_peak = 0;
    uint64_t bytes_vtx = 0, bytes_tex = 0;  // copied into the ring
    uint64_t mips_filled = 0;                 // geometry cache uploads
    // CPU time per phase (ns): targets+textures pre-pass, the setters' state bound, the draw calls' pipelines and
    // commands; frames counted for averages
    uint64_t predicated = 0, zpass_dumps = 0, t_bind = 0, t_vkimg = 0, t_heap = 0, t_tex_load = 0, t_pipe = 0, t_set = 0, t_cmd = 0, binds = 0, t_frames = 0, t_draws = 0, memo_hits = 0, memo_misses = 0;
    uint64_t t_wait = 0, t_submit = 0;  // waiting for the GPU (fences), vkQueueSubmit2
    // CPU time (ns) spent translating shaders and building pipelines, on whatever thread did it
    std::atomic<uint64_t> t_translate{0}, t_pipeline_build{0};
    std::atomic<uint64_t> waiting_pipeline{0};  // pipelines a draw built itself (not yet built by a compile thread)
    uint64_t t_acquire = 0, t_present_call = 0, t_frame_end = 0, t_cache_save = 0;
    uint64_t max_acquire = 0, max_present_call = 0, max_frame_end = 0, max_cache_save = 0;
    double gpu_span_ns = 0, gpu_span_max_ns = 0;
    uint64_t gpu_span_count = 0;
    // engine resources: uses with an unchanged epoch, moves with the same contents, real changes
    // (census) memory still write-tracked: textures by key -> bytes, geometry lookups
    uint64_t why_ib_range = 0;  // indexed draws whose range is outside their engine index buffer
    uint64_t geo_unowned = 0;  // draws whose vertices or indices are in memory that is no engine resource (BLOCKER)
    std::unordered_map<std::string, uint64_t> skip;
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
    std::vector<uint64_t> lt_refs;  // (D1_NG_CHECK_LIFETIME) geometry allocations its draws bind: block << 40 | offset
    std::vector<VkDescriptorPool> pools;            // descriptor sets of this submission's draws
    nb::ConstantSets constant_sets;
    size_t pool = 0;                                // the pool being allocated from
    // its command and descriptor memory is empty: the completion thread empties it once the GPU is done (clean_slot),
    // so that a list starting has nothing to free while it holds the renderer's lock
    bool clean = true;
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
    // targets copied for the CPU (recording_read_back): from the buffer to its memory when the submission is done
    struct ReadBack { const uint8_t* from; uint64_t memory, mapping; uint32_t row, pitch, rows; };
    std::vector<ReadBack> read_backs;
};

struct GeoBlock {
    Buffer buf;
    bool device_local = false; // unmapped GPU-owned geometry pool, written by transfer commands
    std::map<uint64_t, uint64_t> free;  // offset -> size
};

// Window presentation: a frame at the window's size is rendered in the window's own image (window_frames.h); another is
// put there at its end (DisplayOutput).
struct Swapchain : nb::WindowChain {
    std::vector<std::unique_ptr<Image>> targets;  // the swapchain's images, as render targets
    bool settled = false;    // the chain is the one the window wants (as of the last frame shown)
    bool failed = false;     // no surface / no swapchain support: stop trying
    DisplayOutput output;
    Image* drawn(uint32_t display) const { const auto f = frames.drawn(display); return f ? targets[f->image].get() : nullptr; }
};

struct Renderer {
    Options opt;
    Context ctx;
    std::mutex m;
    std::condition_variable submitted;  // [m] recorded lists went to the GPU (their slots come free next)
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
    uint64_t cmem_outside = 0;  // constant buffers bound outside it (draws skipped)
    std::atomic<uint64_t> records_floor{0};  // min_live_submit() when last computed
    uint64_t constant_memory(void* base, uint64_t size);
    void publish_records_floor();
    uint64_t ring_head = 0;                 // absolute position of the next ring allocation
    std::vector<Sub> subs;
    std::deque<uint32_t> inflight;          // submitted, in order
    std::vector<uint32_t> idle_subs;
    uint64_t serial_next = 1, serial_done = 0;
    std::deque<uint64_t> frame_ends;        // last submission serial of each recent frame
    nb::GpuMemory heap;  // (the backend's: image and buffer device memory)
    nb::Bindless bindless;  // (the backend's: set 0)
    nb::Samplers samplers;  // (the backend's: made as the engine's sampler tags load)
    nb::Images images;   // (the backend's)
    Swapchain sc;
    VkPipelineCache pcache = VK_NULL_HANDLE;
    std::vector<GeoBlock> geo_blocks;  // (reserved up front: never reallocated, read without a lock)
    // geometry blocks (the engine buffers' native allocations), their free lists and geo_bytes under geo_block_m
    std::mutex geo_block_m;
    uint64_t geo_bytes = 0;
    bool geo_alloc(uint64_t size, int& block, uint64_t& off, bool device_local = false);
    void geo_free_now(int block, uint64_t off, uint64_t size);
    void geo_free_later(int block, uint64_t off, uint64_t size);
    uint64_t pcache_saved_pipelines = 0;
    std::atomic<bool> pcache_writing{false};
    uint64_t pcache_saved_precompiled = 0;
    uint64_t pcache_last_attempt_ns = 0;
    void save_pipeline_cache();
    std::unordered_map<uint64_t, std::unique_ptr<Image>> targets;   // (base, format, size)
    std::vector<std::unique_ptr<Image>> retired;                    // replaced targets (still referenced)
    std::unordered_map<uint64_t, std::unique_ptr<Shader>> shaders;
    std::unordered_map<uint64_t, std::unique_ptr<Pipeline>> pipelines;
    std::unique_ptr<Image> dummy[4][3];  // per (TexDim, tex_kind)
    VkImageView dummy_views[gcn::kBindlessImageBindings] = {};
    VkSampler dummy_sampler = VK_NULL_HANDLE;
    nb::ConstantSetStore constant_sets;  // set 1: the draws' constant buffers
    Buffer cb_zero;                                  // (what an unbound constant buffer reads)
    static constexpr uint32_t kQuadIndexQuads = 0x4000;  // (draw_quads' list ends at vertex 0xFFFF)
    Buffer quad_ib;                                  // a quad list's triangles, by quad (draw: 4. Indices)
    VkPipelineLayout pipe_layout = VK_NULL_HANDLE;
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
    Buffer make_native_buffer(uint64_t size, VkBufferUsageFlags usage, VkMemoryPropertyFlags required,
                              VkMemoryPropertyFlags preferred, bool mapped);
    std::unique_ptr<Image> make_image(VkFormat f, uint32_t w, uint32_t h, uint32_t d, uint32_t layers, uint32_t levels,
                                      bool cube, bool is3d, bool depth, bool stencil);
    void destroy_image(Image* img);
    ViewHandle view(Image* img, VkImageViewType type, VkComponentMapping comp, uint32_t base_level, bool depth_aspect, bool stencil_aspect = false);
    uint64_t ring_alloc(uint64_t size, uint64_t align = 256);
    static uint64_t color_format_signature(Image* const* colors) {
        uint64_t sig=0;
        for(unsigned i=0;i<8;++i)
            if(colors[i])sig=mix(sig,uint64_t(colors[i]->format)<<(i*4)|(i+1));
        return sig;
    }
    static uint64_t depth_format_signature(const Image* depth) {
        return depth?(uint64_t(depth->format)|(uint64_t(depth->stencil)<<16)):0;
    }
    uint64_t pipe_key(const Bound& dr,uint64_t color_signature,uint64_t depth_signature) const;
    uint64_t pipe_key(const Bound& dr,Image* const* colors,Image* depth) const {
        return pipe_key(dr,color_format_signature(colors),depth_format_signature(depth));
    }
    // What the command buffer has bound: the engine's setters bind their part at their call (emit), a draw
    // call binds only a pipeline whose inputs a setter changed. Invalid: nothing bound (a new command buffer,
    // or a clear bound its own pipeline): everything is bound again.
    struct DrawState {
        bool valid = false;
        bool pipe_dirty = true;  // a setter (or the pass's targets) changed what the pipeline is made of
        unsigned due = 0;        // what setters changed since it was last bound (kBind*), and of streams and
        uint32_t due_vb = 0, due_cb = 0;  // constants which slots: bound by the next draw that reads them (emit)
        Pipeline* p = nullptr;   // the pipeline bound (its shaders choose each sampler's filtering)
        VkPipeline pipe = VK_NULL_HANDLE;
        uint8_t prim = 0xFF;
        uint32_t state = ~0u;
        uint64_t vb_sig = 0, tex_sig[2] = {};
        uint32_t vmask = 0;
        VkBuffer vb[16]{};
        VkDeviceSize voff[16]{}, vsize[16]{};
        VkViewport vp{};
        VkRect2D sc{};
        uint64_t dyn_key = ~0ull;  // render state + depth/stencil presence the dynamic depth/raster state was set for
        nb::DynamicState dynamic;  // and what is set
        uint32_t writes = 0, writes_state = ~0u, writes_stencil = 0;  // run_writes, and the state it is of
        VkBuffer ib = VK_NULL_HANDLE;
        VkDeviceSize ioff = 0;
        VkIndexType itype = VK_INDEX_TYPE_UINT16;
        uint32_t slot_words[32]{};  // push constants: each stage's texture slots (recompile.h)
        bool words_set = false;     // (all of them, once, in this command buffer)
        VkPipeline cb_pipe = VK_NULL_HANDLE;  // the pipeline all of this was last bound for
        void bind_streams(VkCommandBuffer cmd) const {  // (each run of consecutive slots in one call)
            for (uint32_t m = vmask, s = 0, n; m; m &= ~(((1u << n) - 1) << s))
                s = __builtin_ctz(m), n = __builtin_ctz(~(m >> s)), vkCmdBindVertexBuffers2(cmd, s, n, vb + s, voff + s, vsize + s, nullptr);
        }
    };
    // What one recording (a submission's command buffer) is in the middle of: the main
    // recorder serves the submitting thread; others record lists on the engine's threads.
    struct Recorder {
        VkCommandBuffer cmd = VK_NULL_HANDLE;  // the command buffer being recorded
        uint32_t cur = UINT32_MAX;              // its submission slot (subs)
        uint64_t submit_no = 0;                 // its submission number
        bool in_pass = false;
        nb::RenderSync sync;        // what its work must wait for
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
        uint32_t pass_w = 0, pass_h = 0;
        DrawState dstate;
        bool q_on = false;      // this submission dumps occlusion counters
        int32_t q_active = -1;  // the query counting now (in the current pass)
        int32_t pred_cur = -1;  // the slot predicating draws now (-1: none)
        bool pred_invert = false;
        // recording a list on an engine thread: shared state is taken under the renderer's
        // lock (m) instead of the finer locks the worker threads use while it is held
        bool lr = false;
        // attachments the current pass's draws sample: read from a copy made before the pass
        std::vector<std::pair<Image*, Image*>> snaps;  // (attachment, snapshot)
        // the open instance's input-attachment set (set 2: its colour attachments read in place)
        VkDescriptorSet ia_set = VK_NULL_HANDLE;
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
    };
    // per attachment image, its snapshot image (feedback: a draw sampling what it renders into)
    std::unordered_map<Image*, std::unique_ptr<Image>> snap_img;
    uint64_t snap_copies = 0;
    // A texture slot of a draw that samples an attachment of the pass it draws into (aspect 1 colour or depth, 2
    // stencil), and the view it reads instead when it can't read the attachment as it is: a snapshot's, or (local)
    // the attachment read in place at the draw's own pixel.
    struct ListRecording;
    struct AttachmentRead { uint8_t stage, slot, aspect; bool local; Image* img; ViewHandle view; };
    void read_attachments(ListRecording& L, const Bound& d, AttachmentRead* reads, uint32_t n);
    void snapshot_attachments(ListRecording& L, const Bound& d, AttachmentRead* reads, uint32_t n);
    bool local_read(const ListRecording& L, const Bound& d, const AttachmentRead* reads, uint32_t n, Image* img);
    bool own_pixel_slot(const Bound& dr, uint32_t slot, Image* img);
    VkDescriptorSet input_attachment_set(const ListRecording& L);
    VkDescriptorSetLayout ia_layout = VK_NULL_HANDLE;  // set 2: the colour attachments read in place
    // draws whose samples of an attachment they write are reads of their own pixel (local reads), and why the others are not
    std::atomic<uint64_t> local_reads{0}, local_read_no[7]{};
    // what these draws may write: bit i color target i, bit 8 depth, bit 9 stencil
    uint32_t run_writes(const Bound& dr);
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
    // Records on the upload list (submitted ahead of every list) from here: the recorder to go back to.
    Recorder* upload_list() {
        Recorder* const prev = tr;
        tr = &up_rec, up_rec.lr = true;
        if (up_rec.cur == UINT32_MAX) up_rec.submit_no = submit_seq.load(), begin_record();
        return prev;
    }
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
    // a draw or clear of the open pass wrote these aspects of its attachment
    void pass_wrote(Image* img, uint8_t aspects) {
        if (!img || !aspects) return;
        wrote_target(img, aspects);
        for (auto& x : rc().pass_written)
            if (x.first == img) { x.second |= aspects; return; }
        rc().pass_written.push_back({img, aspects});
    }
    uint64_t snap_reused = 0, snap_failed=0;
    std::atomic<uint64_t> sampled_in_place{0};  // draws' samples of an attachment they do not write, read in place (no copy)
    std::atomic<uint64_t> sampled_depth_in_place{0};  // draws' samples of a depth aspect while they write the stencil, read in place
    Recorder up_rec;  // uploads and target set-up for lists recorded on engine threads
    // the loader thread: engine shaders prepared when the engine binds them (textures and
    // buffers have their own native paths: native_texture_*, engine_buffer_bind)
    struct LoadJob {
        bool vs; uint64_t obj, res;  // (the engine's shader object and the program it held: engine_shader_key)
    };
    std::mutex load_m;
    std::condition_variable load_cv;
    std::deque<LoadJob> load_q;
    std::unordered_set<uint64_t> load_pending; // speculative work only; first use remains authoritative
    static uint64_t load_key(const LoadJob& j) { return mix(mix(j.vs, j.res), j.obj); }
    std::thread loader;
    bool load_on = false;
    std::atomic<uint64_t> ld_stale{0}, ld_dropped{0}, ld_ns{0};
    void start_loader();

    // Engine textures (resource types 1-3) are native textures; the engine object carries its texture's
    // id (marked_texture). The engine's own events drive it: bind and repoint hand over the memory the
    // engine loaded the asset into, a resident-mips change says which mips are there, a CPU write
    // says the contents changed, a pool release ends it. The asset's description (the words the
    // package stores, game data) is converted once per event into the image's layout; the image has
    // the authored full mip chain; a streamed top mip is uploaded into it when it arrives, and
    // dropping it moves the lowest viewed mip. A draw's slot reads the texture's current view.
    struct NativeTexture {
        std::unique_ptr<Image> img;
        uint32_t handle = UINT32_MAX;  // the engine's resource handle (0 entries: free)
        uint32_t gen = 0;              // bumped when the id is given to another texture
        assets::TextureAsset asset;
        uint64_t memory = 0;           // where the engine keeps the asset's bytes
        bool hi_bound = false;         // the engine has every mip bound (its residency query)
        const void* made = nullptr;    // the object of a texture the engine described at its creation (else an asset)
        std::vector<uint8_t> written;  // a texture the engine writes (engine_texture_write): level 0, rows tight
        uint8_t top = 0xff;            // lowest mip with valid contents; 0xff before the first upload
        uint8_t first = 0;             // the authored mip that is the image's level 0 (1: made or trimmed without the sharpest)
        uint64_t dropped = 0;          // when the engine let its sharpest mip go (0: it wants it); the image keeps it while there is room
        std::atomic<uint64_t> view{0}; // the slot's view: id | (dim | kind << 2) << 32 | filterable << 40 | 1 << 41
    };
    struct NativeTextureJob {
        uint32_t tex = 0, gen = 0;
        assets::TextureDesc desc;    // what bytes holds: the low chain or every mip, as the asset stores them;
        tiling::Surface stored;      // or, linear, levels first_level.. as the engine wrote them, one after another
        std::vector<uint8_t> bytes;
        bool linear = false;
        uint32_t first_level = 0;
    };
    static constexpr uint32_t kMaxEngineTextures = 1u << 17;
    std::unique_ptr<std::atomic<NativeTexture*>[]> ntex = std::make_unique<std::atomic<NativeTexture*>[]>(kMaxEngineTextures);
    uint32_t ntex_next = 1;              // (id 0: none)
    std::vector<uint32_t> ntex_free;     // ids released with their pool
    std::shared_mutex ntex_mu;           // the table's entries; taken after m when both are needed
    std::mutex ntex_qm;
    std::condition_variable ntex_cv;
    std::deque<NativeTextureJob> ntex_q;
    bool ntex_on = false;
    alignas(64) std::atomic<uint64_t> ntex_gen{1};  // bumped whenever a texture's view changes
    std::atomic<uint64_t> ntex_events{0}, ntex_uploads{0}, ntex_drops{0}, ntex_trimmed{0}, ntex_clock{0}, ntex_created{0}, ntex_retired{0},
        ntex_rejected{0}, ntex_bytes{0}, ntex_ns{0}, ntex_snapshot_ns{0};
    enum class TexEvent { bind, repoint, mips };
    void engine_texture_event(void* obj, uint32_t handle, TexEvent ev, uint64_t low, uint64_t high);
    NativeTexture* engine_texture_entry(void* obj, uint32_t handle, bool make, uint32_t& id, const assets::TextureAsset* made = nullptr,
                                        uint32_t made_format = 0);
    static uint64_t dummy_view(const NativeTexture& e);
    bool engine_texture_create(void* obj, uint32_t handle, uint32_t format, uint32_t width, uint32_t height, uint32_t mips);
    void engine_texture_built(void* obj, uint32_t handle, const uint8_t* blocks, uint32_t first_level, uint32_t levels);
    void engine_texture_write(const void* obj, const uint8_t* src, uint32_t stride, uint32_t row_bytes, uint32_t rows);
    void engine_textures_released(uint32_t pool, const void* made);
    bool engine_texture_resident(const void* obj);
    void native_texture_load(NativeTextureJob& j, std::unique_ptr<Image>& replaced);
    void texture_loader();
    void trim_textures();
    void print_texture_stats();
    void native_texture_publish(NativeTexture& e);  // (with ntex_mu held exclusively)
    // Native buffers: one per engine vertex or index buffer object, which holds its reference
    // (kBufferRef | id: VertexBufferData::native_buffer, IndexBufferData::native_buffer). A buffer the
    // engine loads is device-local, built from the bytes it hands over at the bind (engine_buffer_bind);
    // moves and re-points keep it (they change where the engine keeps the bytes, never the bytes). A
    // buffer the engine writes (vertex_buffer_lock, kind 1) is host-visible geometry memory mapped for
    // good: the engine writes its vertices straight into it and draws read them there, each lock renaming
    // it (the old allocation retires once the GPU is done), as a PC driver renames a buffer mapped for a
    // discarding write. A buffer ends where the engine frees its object (tag_object_free) or destroys
    // its package's pool.
    static constexpr uint32_t kBufferRef = 0xD1000000u;
    struct NativeBuffer {
        uint64_t size = 0;
        int block = -1;         // its geo_blocks allocation
        uint64_t off = 0;
        uint64_t object = 0;    // the engine object holding it (a free is checked against it)
        uint32_t handle = UINT32_MAX, pool = UINT32_MAX;  // the resource bound into it, its package pool
        bool dynamic = false, live = false;
    };
    std::shared_mutex nbuf_mu;  // the table; taken after m when both are needed
    // Where each buffer is, for draws: read without a lock, written with the table's held. (at: block + 1 << 40 | offset;
    // 0: nowhere)
    static constexpr uint32_t kMaxBuffers = 1u << 18, kMaxGeoBlocks = 1024;
    struct BufferPlace { std::atomic<uint64_t> object{0}, at{0}; };
    std::unique_ptr<BufferPlace[]> places = std::make_unique<BufferPlace[]>(kMaxBuffers);
    std::atomic<VkBuffer> block_buffer[kMaxGeoBlocks]{};
    void place(uint32_t id) {
        const NativeBuffer& e = bufs[id];
        places[id].object.store(e.object, std::memory_order_relaxed);
        places[id].at.store(e.live && e.block >= 0 ? uint64_t(e.block + 1) << 40 | e.off : 0, std::memory_order_release);
    }
    alignas(64) std::atomic<uint64_t> nbuf_gen{1};  // bumped whenever a buffer's native allocation appears, changes or goes
    std::vector<NativeBuffer> bufs = std::vector<NativeBuffer>(1);  // by id [nbuf_mu]
    std::vector<uint32_t> buf_free;
    uint32_t buffer_id(uint32_t ref, uint64_t object) const {  // [nbuf_mu] (0: no live buffer of that object)
        const uint32_t id = ref & 0xFFFFFF;
        return (ref & 0xFF000000u) == kBufferRef && id && id < bufs.size() && bufs[id].live && bufs[id].object == object ? id : 0;
    }
    uint32_t buffer_new(uint64_t object);  // [nbuf_mu exclusive]
    void buffer_end(uint32_t id);          // [nbuf_mu exclusive]
    struct BufferCopy { VkBuffer from; int block; VkBufferCopy region; };
    std::mutex buf_copy_m;               // the copies to record (record_buffer_copies); taken last
    std::vector<BufferCopy> buf_copies;
    std::vector<Buffer> buf_pages;       // their staging pages, the last being filled
    uint64_t buf_page_used = 0;
    bool buffer_copy(int block, uint64_t off, const uint8_t* bytes, uint64_t size);
    void buffer_memory_end(NativeBuffer& e);  // [nbuf_mu exclusive]
    void record_buffer_copies();              // [m]
    std::atomic<uint64_t> nbuf_events{0}, nbuf_moves{0}, nbuf_uploads{0}, nbuf_bytes{0}, nbuf_retired{0},
        nbuf_rejected{0}, nbuf_unowned{0}, nbuf_ns{0};
    uint32_t engine_buffer_bind(uint32_t ref, uint64_t object, uint32_t handle, uint64_t base, uint64_t size);
    void engine_buffers_released(uint32_t pool);
    std::atomic<size_t> geo_published{0};  // geo_blocks readable without geo_block_m
    std::atomic<uint64_t> dyn_allocs{0}, dyn_bytes{0}, dyn_failed{0};
    void* dynamic_buffer_memory(uint64_t object, uint32_t& ref, uint64_t bytes);
    void buffer_free(uint32_t ref, uint64_t object);
    bool native_buffer(BufferUse& b);
    void resolve_material(Bound& d, unsigned parts = kMaterialAll, uint32_t slots = ~0u);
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
    uint64_t texture_upload_failures=0;
    std::atomic<uint64_t> expired_gpu_results{0};  // query results whose guest mapping expired before they landed
    std::atomic<uint64_t> lr_lists{0}, lr_ns{0}, lr_wait_ns{0}, lr_sub_ns{0};  // (statistics)
    // The engine's render-target records (engine/gfx/render_target_records.h): each record's image is made at the
    // engine's own fill, from what the engine asks for (target_filled), and so is the view its users sample it
    // through (target_view). Which fill made which image is the native backend's (backend/render_targets.h).
    uint32_t target_filled(const NativeTargetFill& t);
    uint32_t target_view(const NativeTargetFill& t, NativeTargetSource source);
    void target_written(uint32_t id, const uint8_t* rows, uint32_t pitch);
    uint64_t rec_fills = 0, rec_made = 0, rec_memory = 0;
    std::atomic<uint64_t> rec_unready{0}, unnamed_samples{0};  // (statistics)
    ViewHandle record_view(Image* img, bool stencil, uint32_t view);  // (view: nb::view of the fill)
    void publish_view(uint32_t id, uint32_t fill);
    static Image* image_of_ref(uint32_t ref) { return reinterpret_cast<Image*>(nb::image_of(ref) & ~uintptr_t(3)); }
    uint64_t binds_by_record = 0, binds_unrecorded = 0;
    Image* make_color_target(uint32_t slice_max, uint64_t base, VkFormat f, uint32_t w, uint32_t h, uint32_t swap);
    Image* make_depth_target(uint64_t base, VkFormat f, uint32_t w, uint32_t h, bool stencil);
    uint32_t display_record(uint32_t index, uint32_t w, uint32_t h);  // (under m)
    std::atomic<uint64_t> lr_draws{0}, lr_attachment_draws{0}, lr_clears_at_call{0}, lr_passes_at_draw{0};  // (draws; those that sample an attachment of their pass)
    std::atomic<uint64_t> lr_phase[4]{};  // attachment reads, everything before the draw (they, the pass begun), draws, list ends
    // A list recorded as the engine builds it: each segment (the items since the last target binding)
    // is recorded into the list's own command buffer when the context binds new targets, not replayed
    // at the list's end (docs/native-port-plan.md, renderer step 2).
    struct ListRecording;
    struct ListScope;
    void recording_open(ListRecording& L);
    void recording_sync(ListRecording& L, const uint32_t* refs, uint8_t mask);
    void recording_targets(ListRecording& L, const uint32_t* color_refs, uint32_t depth_ref);
    struct PassClear { uint32_t mask; const NativeClearValues& v; const int32_t* vp; };  // a clear that opens a pass
    bool open_pass(ListRecording& L, const PassClear* clear = nullptr);
    static void recording_bind(ListRecording& L, unsigned what, uint32_t slots = ~0u);
    void recording_clear(ListRecording& L, const Bound& d, uint32_t mask, const NativeClearValues& v);
    void recording_copy(ListRecording& L, uint32_t src, uint32_t dst, const uint32_t* rect);
    void recording_read_back(ListRecording& L, uint32_t src, uint64_t memory, uint32_t pitch);
    void recording_zpass(ListRecording& L, uint64_t dest);
    void recording_predicate(ListRecording& L, uint64_t base, bool visible);
    void recording_draw(ListRecording& L, Bound& d, const DrawCall& call);
    void draw_reading(ListRecording& L, Bound& d, const DrawCall& call, const AttachmentRead* reads, uint32_t n);
    bool recording_end(ListRecording& L, uint32_t& handle);
    void recording_abort(ListRecording& L);
    void submit_recorded(const std::vector<uint32_t>& handles);
    void discard_recorded(uint32_t handle);
    Recorder main_rec;
    static constinit thread_local Recorder* tr;  // this thread's recorder (null: the main one)
    Recorder& rc() { return tr ? *tr : main_rec; }
    std::atomic<uint64_t> submit_seq{0};
    // pipeline() results by a hash of everything they depend on, valid for one targets_gen
    struct PipeMemo { uint64_t key = 0, gen = 0; Pipeline* p = nullptr; };
    std::vector<PipeMemo> pipe_memo = std::vector<PipeMemo>(1u << 14);
    // submissions
    void begin_record();
    void submit(const VkSemaphoreSubmitInfo* wait = nullptr, const VkSemaphoreSubmitInfo* signal = nullptr);
    void submit_sub(uint32_t i, const VkSemaphoreSubmitInfo* wait = nullptr, const VkSemaphoreSubmitInfo* signal = nullptr, uint32_t waits = 1);
    void submit_acquired(uint32_t i);
    void submit_recorded_group(const uint32_t* slots,size_t count);
    uint64_t grouped_submissions=0,queue_calls_saved=0;
    uint64_t min_live_submit() const;
    uint64_t oldest_ring() const;
    uint64_t ring_oldest = 0;  // a lower bound of oldest_ring()
    uint64_t ring_worker_reserved=0,ring_worker_payload=0;
    VkSemaphore timeline = VK_NULL_HANDLE;  // value = serial of the last completed submission
    // The completion thread: each submission's results when the GPU is done with it, then the end-of-pipe work
    // (after_gpu) that waits for it.
    struct Done { uint64_t serial; std::function<void()> fn; };
    std::mutex done_m;
    std::condition_variable done_cv;
    std::deque<Done> done_q;
    void completion_loop();
    std::deque<std::pair<uint64_t, uint32_t>> done_subs;   // (serial, slot) submitted, results not taken yet [done_m]
    std::atomic<uint64_t> results_done{0};                 // the last submission whose results the completion thread wrote
    std::atomic<uint64_t> cleaned{0};                      // the last one whose slot it emptied after that
    void clean_slot(Sub& sb);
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
    void barrier();
    void before_upload(Image* img);
    void flush_uploads();
    Image* color_target(uint32_t ref);  // ref: the record fill it is (kNoFill: none)
    Image* depth_target(uint32_t ref);  // ref: the record fill (kNoFill: none)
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
    void write_read_backs(Sub& sb);
    std::atomic<uint64_t> source_writes{0};  // (statistics: target_written calls)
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
    static_assert(sizeof(DiskPipeSpec) == 176, "no implicit padding: specs are hashed and stored as bytes");
    // The game's shaders, converted ahead of time (backend/shader_library). What a draw needs that is not in it
    // is converted here and added: counted, by what was new (a variant of a known program / the program /
    // no content to name it by), and named in the log.
    nb::ShaderLibrary shader_library;
    nb::ShaderLibrary::Writer shaders_made{shader_library};
    uint64_t shaders_from_library = 0, made_variant = 0, made_program = 0, made_unnamed = 0;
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
    alignas(64) std::atomic<uint64_t> shader_mask_epoch{1};
    std::unordered_map<uint64_t, uint64_t> obj_tex_mask64;
    uint64_t shader_code_hash(const uint8_t* obj, bool vs, uint64_t res);
    uint64_t shader_tex_mask64(const uint8_t* obj, bool vs, uint64_t res) const;
    void publish_shader_mask(uint64_t key, uint16_t mask);
    void warm_shader_specs(const uint8_t* obj, bool vs, uint64_t res);
    void load_pipeline_specs();
    // (called with pipe_m held; it is released while a shader translates)
    Shader* shader(const Bound& dr, bool vs, const gcn::TexDim* dims, const uint8_t* kinds, uint32_t uint_in = 0,
                   uint32_t sint_in = 0, uint32_t scaled_in = 0);
    // what this GPU supports per format (cached): vertex buffers, sampling, rendering
    VkFormatProperties format_props(VkFormat f) { return images.format_props(f); }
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
        VkFormat f = fmt::vertex_format(dfmt, nfmt);
        if (f == VK_FORMAT_UNDEFINED) return VK_FORMAT_R32G32B32A32_SFLOAT;
        if (vertex_ok(f)) return f;
        if (nfmt == 2 || nfmt == 3) {
            const VkFormat i = fmt::vertex_format(dfmt, nfmt == 2 ? 4 : 5);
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
    Pipeline* pipeline_resolve(const Bound& dr, Image* const* colors, Image* depth);
    bool begin_pass(const ListRecording& L, const PassClear* clear);
    uint64_t par_draws = 0;
    void end_pass();
    void order(Image* const* imgs, size_t n);
    void flush_targets(const uint32_t* refs, uint8_t mask);
    std::atomic<uint64_t> syncs{0}, syncs_at_pass_end{0}, syncs_coalesced{0};
    // engine target flushes: calls, and per named target: no native image, already readable, readable at the
    // open pass's end, given a barrier now (and how many of those ended the open pass)
    std::atomic<uint64_t> target_flushes{0}, flush_no_image{0}, flush_clean{0}, flush_at_pass_end{0}, flush_now{0},
        flush_split_pass{0};  // (statistics: the engine's sync points recorded as barriers)
    std::atomic<uint64_t> pass_ends{0}, attach_orders{0};  // (statistics: passes ended, attachments ordered after one)
    void skip(const char* why) {
        ++st.skipped;
        ++st.skip[why];
    }
    // What a list's recording adds to the statistics (merged at its end), and its part of the ring.
    struct Rec {
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        uint64_t t_pipe = 0, t_set = 0, t_cmd = 0, draws = 0, binds = 0, bytes_vtx = 0, predicated = 0, memo_tl = 0;
        // Reading the clock costs as much as recording a draw: one in kTimed is timed, any of a list's as likely (its first sets all state).
        static constexpr uint32_t kTimed = 64;
        uint32_t calls = 0;
        bool timed = false;
        uint64_t attachment_draws = 0, t_attachment = 0, t_before = 0, t_draw = 0;
        uint64_t clock() const { return timed ? now_ns() : 0; }
        uint64_t since(uint64_t t0) const { return timed ? (now_ns() - t0) * kTimed : 0; }
        uint64_t chunk_pos = 0, chunk_end = 0, chunk_reserved = 0, chunk_payload = 0;
    };
    std::mutex pipe_m, skip_m;
    // Pipeline compiles run on their own threads, never on a thread that records draws or holds pipe_m:
    // a draw whose pipeline is not built yet builds it itself (st.waiting_pipeline), never skips.
    struct PipelineJob;
    std::mutex memo_m;  // pipe_memo
    Pipeline* draw_pipeline(const Bound& dr, Image* const* colors, Image* depth, uint64_t key);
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
    void precompile_shader(bool vs, const gcn::Result& r);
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
    struct ListRecording {
        Recorder R;
        Rec run;
        bool queries_reset = false;
        // The targets the engine bound (recording_targets), and whether their render pass is open: the first draw
        // or clear into them begins it (open_pass), so targets nothing is drawn to cost none. A later draw whose
        // textures and geometry are all native GPU objects is recorded into it at its call (recording_draw).
        bool pass_open = false, targets = false;
        uint64_t pass_key = 0;
        Image* colors[8] = {};
        Image* depth = nullptr;
        uint32_t color_refs[5] = {}, depth_ref = 0;  // (the record fills they are)
        uint64_t color_sig = 0, depth_sig = 0;       // (their formats: part of a pipeline's key)
        uint32_t written = 0;                        // the attachments the pass's draws wrote so far (run_writes)
        AttachmentRead reads[2 * 16];                // the attachments the draw samples (recording_draw)
        bool reads_none = false;                     // the last draw's textures were none of these targets
        uint32_t slice(uint32_t k) const {           // (the slice of a layered target this binding renders)
            const uint32_t code = k < 5 && colors[k] ? nb::binding_slice(color_refs[k]) : 0;
            return code ? code - 1 : 0;
        }
        void reset() { this->~ListRecording(), new (this) ListRecording; }  // (as made)
        uint64_t key() const {                       // the render pass of these targets
            uint64_t k = uint64_t(depth);
            for (uint32_t i = 0; i < 8; ++i) k = mix(mix(k, uint64_t(colors[i])), slice(i));
            return k;
        }
    };
    void merge(const Rec& r) {
        st.t_pipe += r.t_pipe, st.t_set += r.t_set, st.t_cmd += r.t_cmd, st.draws += r.draws, st.binds += r.binds;
        st.bytes_vtx += r.bytes_vtx, st.predicated += r.predicated;
        st.memo_hits += r.memo_tl;
        lr_draws += r.calls - r.attachment_draws, lr_attachment_draws += r.attachment_draws;
        lr_phase[0] += r.t_attachment, lr_phase[1] += r.t_before, lr_phase[2] += r.t_draw, lr_ns += r.t_before + r.t_draw;
        ring_worker_reserved+=r.chunk_reserved;ring_worker_payload+=r.chunk_payload;
    }
    // A draw call: its pipeline when a setter changed what it is made of, the setters' state it reads that is
    // not on the command buffer yet (emit), then the draw command. False: skipped (a logged reason).
    void emit(ListRecording& L, const Bound& d);
    bool draw_call(ListRecording& L, const Bound& d, const DrawCall& call);
    void clear_into(const Bound& dr, uint32_t mask, const NativeClearValues& v, Image* const* colors, Image* depth, bool done);
    void copy_target(uint32_t src_ref, uint32_t dst_ref, const uint32_t* rect);
    uint64_t target_copies = 0, target_read_backs = 0;
    // presentation
    bool make_swapchain(uint32_t w, uint32_t h);
    void destroy_swapchain(bool keep_surface);
    void present(uint64_t addr);
    bool acquire(uint64_t patience, nb::WindowFrames::Frame& got);
    Image* window_target(uint32_t display, uint32_t w, uint32_t h);
    std::vector<uint32_t> up_tickets;  // the acquires the upload list's next submission waits for
    void end_frame();
    void dump(uint64_t addr, uint32_t w, uint32_t h, uint64_t frame);
    bool save_image(Image* img, const char* path);
    uint64_t frame_first_submit = 0;
};

extern Renderer* g;  // (null: not started)
uint32_t render_state_count();  // (statistics)
inline Renderer::ListRecording& list_of(ListRecording* l) { return *reinterpret_cast<Renderer::ListRecording*>(l); }  // (the API's handle)

// The list's command buffer made current with the renderer lock held: begun at the list's first
// item, and the shared upload slot begun ahead of it. Every item of a list is recorded in one.
struct Renderer::ListScope {
    Renderer& g;
    ListRecording& L;
    std::unique_lock<std::mutex> lk;
    Recorder* const prev;
    const uint64_t t0 = now_ns();
    uint64_t waited = 0;
    void relock() {
        if (lk.try_lock()) return;
        const uint64_t t = now_ns();
        lk.lock(), waited += now_ns() - t;
    }
    ListScope(Renderer& r, ListRecording& l) : g(r), L(l), lk(r.m, std::defer_lock), prev(tr) {
        Recorder& R = L.R;
        R.lr = true;
        tr = &R;
        relock();
        if (R.cur == UINT32_MAX) {  // the list's first segment: its command buffer
            g.retire_completed();  // (before the number is given: with the GPU idle it says everything up to the last one is done: B0369)
            R.submit_no = ++g.submit_seq;
            ++g.st.submits;
            g.begin_record();
            while (R.cur == UINT32_MAX) {  // every slot is recorded and waiting for the queue thread
                const uint64_t t = now_ns();
                g.submitted.wait_for(lk, std::chrono::milliseconds(1));  // (or one has completed)
                waited += now_ns() - t;
                g.retire_completed();
                g.begin_record();
            }
            R.q_on = false;
            R.pred_cur = -1;
            L.run = Rec{};
            L.run.cmd = R.cmd;  // (one ring chunk stream for the list)
        }
        // uploads and new targets into the shared slot, submitted ahead of every list
        tr = &g.up_rec;
        g.up_rec.lr = true;
        g.up_rec.submit_no = R.submit_no;
        g.begin_record();
        tr = &R;
    }
    ~ListScope() {
        tr = prev;
        g.lr_ns += now_ns() - t0, g.lr_wait_ns += waited;
    }
};

}  // namespace d1::ng
