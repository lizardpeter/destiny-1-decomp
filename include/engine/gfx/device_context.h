// The engine's graphics device and its command-list records, as far as cmdlist_begin (007dcce0) uses them.
// Names made up (records/names.tsv); fields not yet understood are padding.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::gfx {

// A command-list record: one per list the device begins, 32 of them in the device globals at +0x2e0.
struct CmdListRecord {
    uint8_t unknown_000[0x18];
    int32_t ready;            // +0x018 set when the list is closed and queued (cleared at begin)
    int32_t order_slot;       // +0x01c the ordering system's slot (007ef890 registers it)
    uint32_t context_index;   // +0x020 the GfxContext the list records on
    int32_t submit_count;     // +0x024 command buffers to submit (cmdlist_begin clears it)
    uint8_t final_close;      // +0x028 closed with a nonzero kind (cmdlist_end)
    uint8_t unknown_029[7];
    // +0x030..+0x634 cleared at begin: the command ranges 007db810 records as the list closes
    uint8_t dcb_ranges[0x400];// +0x030
    int32_t dcb_range_count;  // +0x430
    uint8_t ccb_ranges[0xFC]; // +0x434
    int32_t ccb_range_count;  // +0x530
    uint8_t unknown_534[0x100];  // (+0x230 inside dcb_ranges: the constant buffers' addresses, for the submit)
    uint8_t unknown_634[0x730 - 0x634];
    uint32_t count_730;       // +0x730
    uint8_t unknown_734[0xFC];
    uint32_t count_830;       // +0x830
    uint8_t unknown_834[0xFC];
    uint32_t count_930;       // +0x930 (cmdlist_end: the record's slot in the submit ring)
    uint8_t unknown_934[4];
};
static_assert(sizeof(CmdListRecord) == 0x938);
static_assert(offsetof(CmdListRecord, ready) == 0x18 && offsetof(CmdListRecord, dcb_ranges) == 0x30);
static_assert(offsetof(CmdListRecord, dcb_range_count) == 0x430 && offsetof(CmdListRecord, ccb_range_count) == 0x530);
static_assert(offsetof(CmdListRecord, count_930) == 0x930);

// The device's shared globals (*device).
// A flip's timing sample (8 at globals +0x13310): the flip argument, when it was submitted, when the
// display flipped it, and the queue depths then.
struct FlipSample {
    int64_t arg;              // +0x00
    uint64_t submit_tsc;      // +0x08
    uint64_t flip_tsc;        // +0x10 (0 until seen flipped)
    int32_t gc_queue;         // +0x18
    int32_t flip_pending;     // +0x1c
};
static_assert(sizeof(FlipSample) == 0x20);

struct GfxGlobals {
    const uint16_t* quad_indices;  // +0x000 the shared 16-bit index list draw_quads draws through
    uint8_t unknown_008[0x78];
    int32_t video_out;        // +0x080 the video-out handle
    uint8_t unknown_084[0x10];
    int32_t shown_buffer;     // +0x094 the display buffer of the last frame submitted (frame_submit_done)
    uint8_t unknown_098[8];
    void* flip_queue;         // +0x0a0 the "eq to wait flip" event queue: the GPU's end-of-pipe and flips
    uint8_t unknown_0a8[8];
    int32_t display_buffer;   // +0x0b0 the display buffer the next flip shows
    uint32_t context_index;   // +0x0b4 which of the device's two GfxContexts records next
    uint32_t last_label;      // +0x0b8 the ordering label of the last list closed for a flip
    uint32_t prev_label;      // +0x0bc the one before
    int32_t queued;           // +0x0c0 lists queued
    uint8_t unknown_0c4[4];
    CmdListRecord* ring[64];  // +0x0c8 the submit ring
    uint32_t ring_head;       // +0x2c8
    uint32_t ring_tail;       // +0x2cc the next list to submit
    int32_t ring_count;       // +0x2d0
    uint32_t lock;            // +0x2d4 the scheduler lock id (when threaded)
    uint8_t threaded;         // +0x2d8
    uint8_t unknown_2d9[3];
    uint32_t next_record;     // +0x2dc records used (index of the next one)
    CmdListRecord records[32];// +0x2e0
    uint8_t unknown_129e0[0x132E0 - 0x129E0];
    uint32_t buffer_state[4];     // +0x132e0 per display buffer (device_frame_begin: the next one's 0)
    const struct VsWrapper* fullscreen_vs;  // +0x132f0 draw_fullscreen's shaders
    const void* fullscreen_ps;    // +0x132f8
    uint8_t fullscreen_cb[16];    // +0x13300 and its constant buffer's V#
    FlipSample samples[8];    // +0x13310
    int64_t sample_count;     // +0x13410
    int64_t flip_count;       // +0x13418 flip arguments handed out
    int64_t last_arg;         // +0x13420 the newest flipped argument measured
    int32_t flip_rate;        // +0x13428 0: every vertical blank, 1: every other
    uint8_t unknown_1342c[4];
    uint64_t last_flip_tsc;   // +0x13430
};
static_assert(offsetof(GfxGlobals, context_index) == 0xB4 && offsetof(GfxGlobals, records) == 0x2E0);
static_assert(offsetof(GfxGlobals, shown_buffer) == 0x94 && offsetof(GfxGlobals, flip_queue) == 0xA0 && offsetof(GfxGlobals, display_buffer) == 0xB0);
static_assert(offsetof(GfxGlobals, buffer_state) == 0x132E0 && offsetof(GfxGlobals, fullscreen_cb) == 0x13300);
static_assert(offsetof(GfxGlobals, ring) == 0xC8 && offsetof(GfxGlobals, ring_head) == 0x2C8 && offsetof(GfxGlobals, ring_count) == 0x2D0);
static_assert(offsetof(GfxGlobals, threaded) == 0x2D8 && offsetof(GfxGlobals, samples) == 0x13310);
static_assert(offsetof(GfxGlobals, flip_rate) == 0x13428 && offsetof(GfxGlobals, last_flip_tsc) == 0x13430);

// A GfxContext: the device records on one of two, 0xe60 bytes each, at device +0x60. Only the cached
// state the begin invalidates is named.
struct GfxContext {
    uint64_t dcb_begin;       // +0x000 the draw command buffer: where this list's commands start
    uint64_t dcb_end;         // +0x008 its end
    uint64_t dcb_cursor;      // +0x010 the next command
    uint8_t unknown_018[0x10];
    uint64_t flags;           // +0x028 (bit 1: a dispatch is being recorded)
    uint8_t unknown_030[0x50];
    uint64_t ccb_begin;       // +0x080 the constant command buffer, the same way
    uint8_t unknown_088[8];
    uint64_t ccb_cursor;      // +0x090
    uint8_t unknown_098[0x30];
    const void* view_data;    // +0x0c8 a render view's saved data (cmdlist_begin_inherit)
    int64_t cached_d0[4];     // +0x0d0..+0x0f0 set to -1 (none) at begin
    uint16_t cached_f0;       // +0x0f0
    uint8_t cached_f2;        // +0x0f2
    uint8_t unknown_0f3[7];
    uint8_t cached_fa[0xC4];  // +0x0fa
    uint8_t unknown_1be[7];
    uint32_t cached_1c5;      // +0x1c5 (unaligned)
    uint16_t cached_1c9;      // +0x1c9
    uint8_t cached_1cb;       // +0x1cb
    uint8_t unknown_1cc[0xE60 - 0x1CC];
} __attribute__((packed));
static_assert(sizeof(GfxContext) == 0xE60);
static_assert(offsetof(GfxContext, dcb_cursor) == 0x10 && offsetof(GfxContext, ccb_cursor) == 0x90);
static_assert(offsetof(GfxContext, view_data) == 0xC8 && offsetof(GfxContext, cached_d0) == 0xD0 && offsetof(GfxContext, cached_fa) == 0xFA);
static_assert(offsetof(GfxContext, cached_1c5) == 0x1C5 && offsetof(GfxContext, cached_1cb) == 0x1CB);

// The engine's vertex shader as set_vs takes it (name made up): the shader modifier, the fetch shader's
// address and the Gnm VsShader.
struct VsWrapper {
    uint32_t modifier;            // +0x00
    uint8_t unknown_04[4];
    uint64_t fetch_shader;        // +0x08
    uint8_t unknown_10[4];
    uint8_t gnm_vs[1];            // +0x14 (a Gnm VsShader)
};
static_assert(offsetof(VsWrapper, fetch_shader) == 8 && offsetof(VsWrapper, gnm_vs) == 0x14);

// A vertex layout as set_vertex_layout takes it (name made up): elements, each from one of four streams.
struct VertexLayout {
    uint32_t count;               // +0x00 elements
    uint32_t stride[4];           // +0x04 bytes per vertex of each stream
    struct Element {
        uint32_t format;          // +0x00 (a Gnm buffer data format)
        uint8_t offset;           // +0x04 bytes into the vertex
        uint8_t stream;           // +0x05
        uint8_t unknown_06[2];
    } elements[32];               // +0x14
};
static_assert(offsetof(VertexLayout, elements) == 0x14 && sizeof(VertexLayout::Element) == 8);

// A vertex or index buffer as its tag handle resolves (names made up).
// The fields from +0x00 to +0x1c and +0x34 are those vertex_buffer_create sets up (007d6410) and the lock and
// unlock change (include/engine/gfx/vertex_buffer.h).
struct VertexBufferData {
    uint32_t bytes;               // +0x00 stride * vertices
    int32_t stride;               // +0x04
    uint32_t marker;              // +0x08 0xDDDD0000
    int32_t kind;                 // +0x0c 1: written through vertex_buffer_lock, 0: filled once at creation
    uint32_t type;                // +0x10 4
    uint32_t flags;               // +0x14
    uint32_t writable;            // +0x18 kind == 1
    uint8_t locked;               // +0x1c set by vertex_buffer_lock, cleared by vertex_buffer_unlock
    uint8_t unknown_1d[3];
    // (+0x20..+0x27: padding the original never writes, 007d6410 sets up +0x00..+0x1c and +0x34) the enhanced
    // build's reference to the object's native buffer (P0065, P0067; written by the renderer's calls)
    uint32_t native_buffer;       // +0x20
    uint8_t unknown_24[4];
    uint64_t address;             // +0x28
    int32_t vertices;             // +0x30
    int32_t lock;                 // +0x34 1 while locked
};
static_assert(offsetof(VertexBufferData, native_buffer) == 0x20 && offsetof(VertexBufferData, address) == 0x28);
struct IndexBufferData {
    uint8_t unknown_00[0x2c];
    // (+0x29..+0x2f: padding the original never writes, 007d2730 sets up +0x00..+0x28 and +0x38..+0x40) the
    // enhanced build's reference to the object's native buffer (P0067)
    uint32_t native_buffer;       // +0x2c
    uint64_t address;             // +0x30
    uint32_t wide;                // +0x38 1: 32-bit indices, 0: 16-bit
    uint32_t count;               // +0x3c
};
static_assert(offsetof(VertexBufferData, kind) == 0x0C && offsetof(VertexBufferData, locked) == 0x1C &&
              offsetof(VertexBufferData, vertices) == 0x30 && offsetof(VertexBufferData, lock) == 0x34 && offsetof(IndexBufferData, count) == 0x3C);

// A Gnm render target (11 dwords) and depth render target (13 dwords) as the device caches them.
struct RenderTargetRegs { uint32_t w[11]; };
struct DepthTargetRegs { uint32_t w[13]; };

// The engine's graphics device (one per thread that records: the main one and four workers).
struct GfxDevice {
    GfxGlobals* globals;      // +0x00
    uint8_t unknown_08[8];
    uint32_t state_10;        // +0x10 set to 1 by gfx_device_init and gfx_shutdown
    uint32_t state_14;        // +0x14 set to 0 by gfx_shutdown
    uint8_t unknown_18[8];
    float clear_depth;        // +0x20 the depth clear() clears to
    uint8_t flag_24;          // +0x24 (from a saved state's +0x48; 0: depth reversed, clear() clears to 1 - depth)
    uint8_t clear_stencil;    // +0x25 the stencil value clear() clears to
    uint8_t flag_26;          // +0x26 draws on (from a saved state's +0x49)
    uint8_t unknown_27[0x19];
    alignas(16) float clear_color[4];  // +0x40 the color clear() clears to
    GfxContext* context;      // +0x50 the context recording now
    CmdListRecord* record;    // +0x58 the list being recorded
    GfxContext contexts[2];   // +0x60
    const void* shader_1d20;      // +0x1d20 a shader cache (reset_device_state: 1, none)
    const VsWrapper* vs;      // +0x1d28 the vertex shader last set (set_vs; 1: none, to force the next)
    const void* ps;           // +0x1d30 the pixel shader (a Gnm PsShader) last set (set_ps; 1 the same)
    const void* shader_1d38;      // +0x1d38 shader caches (reset_device_state: 1, none)
    const void* shader_1d40;      // +0x1d40
    uint64_t cache_1d48;          // +0x1d48 the compute shader's (dispatch: 0)
    const void* shader_1d50;      // +0x1d50
    uint8_t unknown_1d58[8];
    const VertexLayout* layout;   // +0x1d60 the vertex layout bound (set_vertex_layout)
    uint32_t index_handle;        // +0x1d68 the index buffer's tag handle bound (set_index_buffer; -1 none)
    uint8_t unknown_1d6c[4];
    const IndexBufferData* index_buffer;  // +0x1d70 and what it resolved to
    uint32_t stream_handle[32];   // +0x1d78 per stream: the vertex buffer's tag handle bound (-1 none)
    uint32_t stream_offset[32];   // +0x1df8 and the byte offset into it
    const void* textures[7][16];  // +0x1e78 per Gnm stage and slot: the texture (T#) last set
    const void* samplers[7][16];  // +0x21f8 the sampler (S#) last set
    uint32_t viewport_xywh[4];    // +0x2578
    float viewport_z[2];          // +0x2588 min, max
    uint32_t scissor[4];          // +0x2590 x, y, w, h
    uint8_t unknown_25a0[8];
    uint32_t state_25a8;          // +0x25a8 (reset_device_state: 0x0fffffff)
    uint32_t state_25ac;          // +0x25ac
    uint32_t state_25b0;          // +0x25b0 (1: stencil states from the table at *01a1f4c0)
    uint32_t blend_preset;        // +0x25b4 index into the preset table at 015d16c0 (0x24 bytes each)
    uint32_t stencil_preset;      // +0x25b8 (set_stencil_preset)
    uint32_t poly_offset_preset;  // +0x25bc (set_poly_offset_preset)
    uint32_t depth_preset;        // +0x25c0 (set_depth_preset)
    uint8_t depth_bounds_on;      // +0x25c4
    uint8_t unknown_25c5[3];
    float depth_bounds[2];        // +0x25c8 min, max
    uint32_t state_25d0[6];       // +0x25d0 register words: [0] depth render control, [1] depth control,
                                  //   [2] blend control, [3] depth-stencil control, [4] stencil ops and
                                  //   masks, [5] stencil reference bytes
    uint32_t stencil_ref;         // +0x25e8 (set_stencil_ref)
    uint8_t stencil_write_mask;   // +0x25ec (clear_depth_stencil's stencil write mask)
    uint8_t unknown_25ed[3];
    uint32_t state_25f0;          // +0x25f0 (the constant engine's mode)
    uint32_t vs_constants_vsharp[4];  // +0x25f4 the V# bind_vs_constant_block (007e2b50) builds
    uint8_t unknown_2604[0xC];
    alignas(4) uint8_t vs_constants[0xA0];  // +0x2610 ten vec4 the device keeps for VS slot 0 (007e2b50)
    DepthTargetRegs depth;        // +0x26b0
    RenderTargetRegs targets[5];  // +0x26e4 (the fifth only restore_viewport_and_targets binds)
    uint8_t index_reset;          // +0x27c0 primitive restart on (set_index_reset)
    uint8_t unknown_27c1[3];
    uint32_t target_flags[4];     // +0x27c4
    uint8_t unknown_27d4[0x2840 - 0x27D4];
    int32_t splash_pending;       // +0x2840 nonzero: hide the system splash screen after the next frame
    uint8_t unknown_2844[0x2860 - 0x2844];
    RenderTargetRegs display_targets[3];  // +0x2860 one per display buffer
    uint8_t flips_started;        // +0x28e4 set once the display buffers have gone round (frame_submit_done)
    uint8_t unknown_28e5;
    uint16_t display_handle;      // +0x28e6 released by gfx_shutdown (000b0850)
    uint8_t unknown_28e8[0x10];
    uint32_t display_width;       // +0x28f8
    uint32_t display_height;      // +0x28fc
};
static_assert(offsetof(GfxDevice, context) == 0x50 && offsetof(GfxDevice, contexts) == 0x60);
static_assert(offsetof(GfxDevice, clear_depth) == 0x20 && offsetof(GfxDevice, clear_color) == 0x40);
static_assert(offsetof(GfxDevice, stencil_write_mask) == 0x25EC);
static_assert(offsetof(GfxDevice, vs) == 0x1D28 && offsetof(GfxDevice, textures) == 0x1E78);
static_assert(offsetof(GfxDevice, cache_1d48) == 0x1D48 && offsetof(GfxDevice, layout) == 0x1D60 && offsetof(GfxDevice, index_buffer) == 0x1D70);
static_assert(offsetof(GfxDevice, stream_handle) == 0x1D78 && offsetof(GfxDevice, stream_offset) == 0x1DF8);
static_assert(offsetof(GfxDevice, samplers) == 0x21F8 && offsetof(GfxDevice, viewport_xywh) == 0x2578);
static_assert(offsetof(GfxDevice, scissor) == 0x2590 && offsetof(GfxDevice, state_25ac) == 0x25AC);
static_assert(offsetof(GfxDevice, depth_bounds_on) == 0x25C4 && offsetof(GfxDevice, state_25d0) == 0x25D0);
static_assert(offsetof(GfxDevice, stencil_ref) == 0x25E8 && offsetof(GfxDevice, state_25f0) == 0x25F0);
static_assert(offsetof(GfxDevice, depth) == 0x26B0 && offsetof(GfxDevice, targets) == 0x26E4);
static_assert(offsetof(GfxDevice, vs_constants_vsharp) == 0x25F4 && offsetof(GfxDevice, vs_constants) == 0x2610);
static_assert(offsetof(GfxDevice, target_flags) == 0x27C4 && offsetof(GfxDevice, display_targets) == 0x2860);
static_assert(offsetof(GfxDevice, splash_pending) == 0x2840 && offsetof(GfxDevice, flips_started) == 0x28E4);
static_assert(offsetof(GfxDevice, state_10) == 0x10 && offsetof(GfxDevice, state_14) == 0x14 && offsetof(GfxDevice, display_handle) == 0x28E6);
static_assert(offsetof(GfxDevice, display_width) == 0x28F8);

// The targets a pass draws into, as set_render_targets takes them (name made up).
struct RenderTargetSet {
    uint32_t target_flags[4];     // +0x000 the colour targets' record ids (0081b130; become the device's target_flags)
    RenderTargetRegs targets[4];  // +0x010
    int32_t enabled[4];           // +0x0c0 1: target i is bound
    uint32_t depth_record;        // +0x0d0 the depth target's record id (0081b130)
    DepthTargetRegs depth;        // +0x0d4
    int32_t depth_enabled;        // +0x108 1: the depth target is bound
    uint32_t tsharps[5][8];       // +0x10c the records' T#s (colour 0-3, depth), as 0081b130 copies them
    uint8_t unknown_1ac[4];
    uint16_t width, height;       // +0x1b0 the full-target viewport (none when either is 0)
};
static_assert(offsetof(RenderTargetSet, targets) == 0x10 && offsetof(RenderTargetSet, enabled) == 0xC0);
static_assert(offsetof(RenderTargetSet, depth) == 0xD4 && offsetof(RenderTargetSet, depth_enabled) == 0x108);
static_assert(offsetof(RenderTargetSet, width) == 0x1B0);

// A render view's saved device state (007db900 saves it; cmdlist_begin_inherit restores it).
struct SavedDeviceState {
    uint32_t viewport_xywh[4];    // +0x000
    float viewport_z[2];          // +0x010
    uint32_t scissor[4];          // +0x018
    uint32_t preset_28;           // +0x028 (007de4a0)
    uint32_t state_2c;            // +0x02c
    uint32_t preset_30;           // +0x030 (007de640)
    uint32_t preset_34;           // +0x034 (007de590)
    uint8_t depth_bounds_on;      // +0x038
    uint8_t unknown_039[3];
    float depth_bounds[2];        // +0x03c
    uint32_t state_44;            // +0x044
    uint8_t flag_48, flag_49;     // +0x048
    uint8_t unknown_04a[2];
    RenderTargetRegs targets[4];  // +0x04c
    uint8_t unknown_0fc[0x2C];
    uint32_t target_flags[4];     // +0x128
    uint32_t depth_record;        // +0x138 unwritten by the original save; the enhanced save puts the depth
                                  //        target's fill reference here (P0062)
    DepthTargetRegs depth;        // +0x13c
    const VsWrapper* vs;          // +0x170 the shaders bound
    const void* ps;               // +0x178
    uint32_t state_180, state_184;// +0x180
    uint32_t state_188[6];        // +0x188
    uint32_t cue_mode;            // +0x1a0
    uint8_t samplers[7][16][16];  // +0x1a4 (S#s)
    uint8_t sampler_set[7][16];   // +0x8a4
    uint8_t textures[7][16][32];  // +0x914 (T#s)
    uint8_t texture_set[7][16];   // +0x1714
    uint32_t context_index;       // +0x1784 the context the view recorded on
    uint8_t unknown_1788[0x10];
    uint8_t context_cache[0xFC];  // +0x1798 the context's cached state, +0xd0..+0x1cc
    // Enhanced save omits the original context cache. DX12 stores the
    // frame-scoped view bindings here, copied by value with this view.
    uint8_t native_view[0x2338 - 0x1894];
    uint8_t view_data[8];         // +0x2338 (its address becomes the context's view_data)
};
static_assert(offsetof(SavedDeviceState, targets) == 0x4C && offsetof(SavedDeviceState, target_flags) == 0x128);
static_assert(offsetof(SavedDeviceState, depth) == 0x13C && offsetof(SavedDeviceState, vs) == 0x170);
static_assert(offsetof(SavedDeviceState, state_188) == 0x188 && offsetof(SavedDeviceState, cue_mode) == 0x1A0);
static_assert(offsetof(SavedDeviceState, sampler_set) == 0x8A4 && offsetof(SavedDeviceState, textures) == 0x914);
static_assert(offsetof(SavedDeviceState, texture_set) == 0x1714 && offsetof(SavedDeviceState, context_index) == 0x1784);
static_assert(offsetof(SavedDeviceState, context_cache) == 0x1798 && offsetof(SavedDeviceState, view_data) == 0x2338);

// cmdlist_begin (007dcce0): take the next record, reset it, register it with the ordering system,
// invalidate the cached state of the context it records on. Returns the record.
D1_GAME_ABI CmdListRecord* cmdlist_begin(GfxDevice* device);

// cmdlist_begin_inherit (007dd6a0): start recording a list another thread began (record), on the
// context and with the device state a render view saved (saved; null: a clean context, as cmdlist_begin).
D1_GAME_ABI void cmdlist_begin_inherit(GfxDevice* device, CmdListRecord* record, uint64_t unused,
                                       const SavedDeviceState* saved);

// cmdlist_end (007dcec0): close the list (kind 1: the frame's last, before a flip): its end label, the
// command ranges, mark it ready and, if it holds commands, queue it in the submit ring and flip the context.
D1_GAME_ABI void cmdlist_end(GfxDevice* device, uint64_t unused, int32_t kind);

// cmdlist_end_worker (007de950): close a worker list (queued already by cmdlist_reserve), mark it ready,
// and submit the ring now if the main thread submits as it goes and the GPU is not behind.
D1_GAME_ABI void cmdlist_end_worker(GfxDevice* device);

// cmdlist_reserve (007dea90): reset a worker's record and queue it in the submit ring before it records.
D1_GAME_ABI void cmdlist_reserve(GfxDevice* device, CmdListRecord* record);

// set_render_targets (007dfd10): bind the set's enabled color targets (a target whose format the device
// cannot render is unbound) and its depth target, and set a full-target viewport when the set has a size.
D1_GAME_ABI void set_render_targets(GfxDevice* device, const RenderTargetSet* set);

// bind_single_rt (007e0240): draw into one color target alone: no other target, no depth, depth and
// blending off, all channels written, a viewport over the whole target.
D1_GAME_ABI void bind_single_rt(GfxDevice* device, const RenderTargetRegs* target);

// restore_viewport_and_targets (007e0430): set the device's cached viewport, blend preset, blend and depth
// controls, five color targets and depth target on its context again, and the constant engine's state.
D1_GAME_ABI void restore_viewport_and_targets(GfxDevice* device);

// set_vertex_layout (007deb70): bind a layout (null: keep the bound one); forgets every stream's buffer.
D1_GAME_ABI void set_vertex_layout(GfxDevice* device, const VertexLayout* layout);
// vertex_layout_create (007e5860): a layout from `count` elements and four streams' strides, allocated
// from the device layer's layout container (null: none). vertex_layout_destroy (007e58f0): back into it.
D1_GAME_ABI VertexLayout* vertex_layout_create(const VertexLayout::Element* elements, int32_t count, const uint32_t* strides);
D1_GAME_ABI void vertex_layout_destroy(VertexLayout* layout);
// set_vertex_stream (007dec20): bind the vertex buffer a tag handle names (-1: none) to one stream, from a
// byte offset (vertices: how many from there; 0, the rest of the buffer).
D1_GAME_ABI void set_vertex_stream(GfxDevice* device, uint32_t handle, uint16_t stream, uint32_t offset, int32_t vertices);
// set_index_buffer (007dee30): bind the index buffer a tag handle names.
D1_GAME_ABI void set_index_buffer(GfxDevice* device, uint32_t handle);

// set_texture (007def20): bind a texture (null or invalid: the dummy at *01a1f4b8) to a slot of one of the
// engine's stages (1..7, mapped to Gnm stages 1, 2, 3, 5, 0, 6, 4), unless it is the one bound.
D1_GAME_ABI void set_texture(GfxDevice* device, int32_t api_stage, uint32_t slot, const void* texture);

// set_texture_gnm_stage (007de8c0): set_texture by Gnm stage. set_ps_texture (007df310), from a tag handle
// set_ps_texture_from_tag (007df250), the dummy set_ps_texture_null (007e1110): the pixel shader's.
D1_GAME_ABI void set_texture_gnm_stage(GfxDevice* device, uint32_t stage, uint32_t slot, const void* texture);
D1_GAME_ABI void set_ps_texture(GfxDevice* device, uint32_t slot, const void* texture);
D1_GAME_ABI void set_ps_texture_from_tag(GfxDevice* device, uint32_t slot, uint32_t handle);
D1_GAME_ABI void set_ps_texture_null(GfxDevice* device, uint32_t slot);
// set_samplers_ps / _vs / _es / _gs (007df420, 007df4b0, 007df540, 007df5c0): count samplers from slot first.
D1_GAME_ABI void set_samplers_ps(GfxDevice* device, uint16_t first, uint32_t count, const void* samplers);
D1_GAME_ABI void set_samplers_vs(GfxDevice* device, uint16_t first, uint32_t count, const void* samplers);
D1_GAME_ABI void set_samplers_es(GfxDevice* device, uint16_t first, uint32_t count, const void* samplers);
D1_GAME_ABI void set_samplers_gs(GfxDevice* device, uint16_t first, uint32_t count, const void* samplers);
// alloc_constant_buffer (007df630): bytes from the context's command buffer, bound as constant buffer slot
// of a Gnm stage; returns them for the caller to fill.
D1_GAME_ABI void* alloc_constant_buffer(GfxDevice* device, uint32_t stage, uint32_t slot, uint32_t bytes);

// The render-state setters (each sets nothing when the device already has the value):
// set_blend_preset (007de4a0), set_depth_preset (007de590), set_poly_offset_preset (007de640): a row of the
// preset tables at 015d16c0 / 015d2390 / 015d2420. set_depth_bounds (007de710). set_primitive_setup (007de860).
// set_stencil_preset (007e0de0) with a reference value, set_stencil (007e0f70) with the device's, and
// set_stencil_ref (007e0f90). set_index_reset (007e2a80): primitive restart.
D1_GAME_ABI void set_blend_preset(GfxDevice* device, uint32_t preset);
D1_GAME_ABI void set_depth_preset(GfxDevice* device, uint32_t preset);
D1_GAME_ABI void set_poly_offset_preset(GfxDevice* device, uint32_t preset);
D1_GAME_ABI void set_depth_bounds(GfxDevice* device, uint8_t on, float lo, float hi);
D1_GAME_ABI void set_primitive_setup(GfxDevice* device, uint32_t mode);
D1_GAME_ABI void set_stencil_preset(GfxDevice* device, uint32_t preset, uint8_t ref);
D1_GAME_ABI void set_stencil(GfxDevice* device, uint32_t preset);
D1_GAME_ABI void set_stencil_ref(GfxDevice* device, uint32_t ref);
D1_GAME_ABI void set_index_reset(GfxDevice* device, uint8_t on);

// dispatch (007e0780): run a compute shader over x*y*z thread groups; wait: 1 to wait for it to finish
// before the list goes on (an end-of-shader label and a wait on it).
D1_GAME_ABI void dispatch(GfxDevice* device, const void* cs, uint32_t x, uint32_t y, uint32_t z, int32_t wait);

// set_viewport_scissor (007dfac0): a viewport and depth range, the scissor the same rectangle. set_viewport
// (007de370): the viewport alone.
D1_GAME_ABI void set_viewport_scissor(GfxDevice* device, uint32_t x, uint32_t y, uint32_t w, uint32_t h, float zmin, float zmax);
D1_GAME_ABI void set_viewport(GfxDevice* device, uint32_t x, uint32_t y, uint32_t w, uint32_t h, float zmin, float zmax);

// draw_fullscreen (007e2cb0): the built-in full-target draw (a 3-vertex rect list, blend preset 1, depth
// preset 1), its vertex constants 1/w, 1/h, u, v.
D1_GAME_ABI void draw_fullscreen(float u, float v, GfxDevice* device, int32_t w, int32_t h);
// bind_vs_constant_block (007e2b50): copies the device's ten VS constants (+0x2610) into fresh constant
// memory and binds it as VS constant buffer 0 through the V# at +0x25f4 (called from 007cad10).
D1_GAME_ABI void bind_vs_constant_block(GfxDevice* device);
// wait_for_flip (007e5450): once flips have started, waits for an event on the flip queue, then records
// the presenter's flip status in the flip samples, polling until fewer than 3 flips are queued.
// From 007e6420, 007ed5f0.
D1_GAME_ABI void wait_for_flip(GfxDevice* device);
// frame_submit_done (007e56c0): the next display buffer (of 3), flips started once it wraps to 0, the
// splash screen hidden once, the shown buffer recorded, then the driver's submit-done and 0092bae0.
// From 007e6420, 007eb440.
D1_GAME_ABI bool frame_submit_done(GfxDevice* device);
// gfx_shutdown (007e5330): with video out open, waits on the flip queue while a flip is pending and closes
// it; then releases the display handle (000b0850) and marks the device not running and shut down.
// From 007e3860.
D1_GAME_ABI bool gfx_shutdown(GfxDevice* device);
// gfx_device_init (007e40a0): the device's setup, on globals its creator (007e3740) filled with the two
// contexts' command memories (+0x08, +0x10) and their size (+0x18). The 1920x1080 display size, the ordering system's
// state (once), the submit ring and its lock, the two contexts (00f8eba0), the display render-target
// formats and the three display buffers (00f81f80, memory filled with 0xff), video out (opened, the flip
// queue with its end-of-pipe and flip events, buffer attributes, flip rate 1, the buffers registered),
// the shared 16-bit index list, the vertex-layout pool, the clear defaults, the built-in shaders
// (globals +0x20..+0x78), then 007e5220, the device's +0x10 set and 007dc7b0. From 007e3740.
// 007dc7b0: the device's default textures (white 026df294, black 026df2b4) and sampler (026df2d4).
D1_GAME_ABI void device_default_resources(GfxDevice* device);
// (its default-sampler block, a part of it shared with its enhanced override: not a function of the original)
void default_sampler_init();
// 007db900: the device state a list inheriting it restores (cmdlist_begin_inherit), saved for a render view.
D1_GAME_ABI void device_save_state(SavedDeviceState* saved, GfxDevice* device);
D1_GAME_ABI bool gfx_device_init(GfxDevice* device, GfxGlobals* globals);

// A color in one SSE register (the clears take it in xmm0).
typedef float Color4 __attribute__((vector_size(16)));

// clear_color_targets (007e2480): clear the color targets mask names (bits 2..5) to color: those a fast
// clear does not take, with the built-in clear shaders over the whole target; the device's state after.
D1_GAME_ABI void clear_color_targets(Color4 color, GfxDevice* device, uint32_t mask);

// clear_depth_stencil (007e2760): clear depth (mask bit 6) to depth and stencil (bit 7, when the depth target
// has stencil) to stencil, with a built-in full-target draw; the device's state after.
D1_GAME_ABI void clear_depth_stencil(float depth, GfxDevice* device, uint32_t mask, uint8_t stencil);
// clear (007e2a00): clear what mask names (bits 2..5 color targets 0..3, 6 depth, 7 stencil) to the device's
// clear values.
D1_GAME_ABI void clear(GfxDevice* device, uint32_t mask);

// clear_depth_by_draw (007df850): clear a depth target (one the device can clear, 00f7e4c0) with a built-in
// draw over it, wait for it, and put the device's viewport and depth target back.
D1_GAME_ABI void clear_depth_by_draw(GfxDevice* device, const DepthTargetRegs* target);

// decompress_target (007e2000): undo a color target's compression before it is read as a texture (false:
// it has none).
D1_GAME_ABI bool decompress_target(GfxDevice* device, const RenderTargetRegs* target, uint32_t shift);

// copy_texture (007e0040): copy source (as a texture) into a color target with a built-in draw, then wait.
D1_GAME_ABI void copy_texture(GfxDevice* device, const void* source, const RenderTargetRegs* target);

// resolve_depth (007e08a0): copy a depth target's data into another's surface, as 32-bit color, with a built-in
// draw (no wait).
D1_GAME_ABI void resolve_depth(GfxDevice* device, const DepthTargetRegs* source, const DepthTargetRegs* dest);

// copy_depth (007e0ae0): copy a depth target's depth (and, when both have it, stencil through resolve_depth)
// into another with built-in draws.
D1_GAME_ABI void copy_depth(GfxDevice* device, const DepthTargetRegs* source, const DepthTargetRegs* dest);

// gpu_flush_wait (007e03a0): the GPU finishes everything recorded before it (label, wait, cache flush).
D1_GAME_ABI void gpu_flush_wait(GfxDevice* device);
// unbind_texture_everywhere (007e1510): bind the dummy texture wherever texture is bound.
D1_GAME_ABI void unbind_texture_everywhere(GfxDevice* device, const void* texture);

// An occlusion query as the engine keeps it (name made up).
struct OcclusionQuery {
    int32_t busy;                 // +0x00 nonzero: in flight, begin and end do nothing
    uint32_t native_query;        // +0x04 DX12 frame and heap slot, formerly padding
    uint64_t* counters;           // +0x08 16 counters the GPU writes
};
static_assert(offsetof(OcclusionQuery, counters) == 8);
// occlusion_begin (007e12c0), occlusion_end (007e1390): count the samples the draws between them pass.
D1_GAME_ABI void occlusion_begin(GfxDevice* device, OcclusionQuery* const* query);
D1_GAME_ABI void occlusion_end(GfxDevice* device, OcclusionQuery* const* query);
// predicate_begin (007e14b0), predicate_end (007e14d0): the draws between them run only when the query's
// samples passed (begin: the query's counters, visible on; nothing while the query is busy). From 007fc800.
D1_GAME_ABI void predicate_begin(GfxDevice* device, OcclusionQuery* const* query);
D1_GAME_ABI void predicate_end(GfxDevice* device, OcclusionQuery* const* query);
// cmdlist_end_and_submit (007dce80): an end-of-pipe interrupt on the context, then cmdlist_end (kind 1)
// and device_submit_queued. From 007e6420, 007eb440.
D1_GAME_ABI void cmdlist_end_and_submit(GfxDevice* device);

// compute_copy (007e05c0): copy a w by h rectangle from source (sx, sy) to dest (dx, dy) with the built-in
// compute shader, and wait for it.
D1_GAME_ABI void compute_copy(GfxDevice* device, const void* source, int32_t sx, int32_t sy, int32_t w, int32_t h,
                              const void* dest, int32_t dx, int32_t dy);

// flush_render_targets (007df6e0): flush a target set's color targets out of the caches, to be read.
D1_GAME_ABI void flush_render_targets(GfxDevice* device, const RenderTargetSet* set);

// device_frame_begin (007dcb50): record the last flip's timing, empty the ring and records, begin the frame's
// first list, rewind the context and forget every cached state.
D1_GAME_ABI bool device_frame_begin(GfxDevice* device);
// present_prepare (007e5590): begin the frame (device_frame_begin), all channels written, a full-display
// viewport, the display mode changed if resolution differs from the current one, and the display buffer's
// target bound as target 0.
D1_GAME_ABI bool present_prepare(GfxDevice* device, const uint16_t* resolution);
// device_frame_reset (007dcaf0): rewind the context's command buffers and forget every cached state.
D1_GAME_ABI void device_frame_reset(GfxDevice* device);
// set_fast_clear_color (007e1b60): a color target's fast-clear color, packed for its bits per pixel.
D1_GAME_ABI void set_fast_clear_color(Color4 color, GfxDevice* device, uint32_t bits, uint32_t target);
// clear_by_compute (007e1d10): fill a buffer with a repeated pattern on the GPU, and wait for it.
D1_GAME_ABI void clear_by_compute(GfxDevice* device, void* dest, uint32_t bytes, const void* pattern, uint32_t pattern_bytes);

// fast_clear_target (007e1ea0): fast-clear a color target to color (its metadata zeroed, its clear color set).
D1_GAME_ABI bool fast_clear_target(Color4 color, GfxDevice* device, const RenderTargetRegs* target, uint32_t slot);

// reset_device_state (007dc270): forget every cached binding and state (full: the register words and stencil
// too) and, on a context, set the console context back to nothing bound.
D1_GAME_ABI void reset_device_state(GfxDevice* device, uint8_t full);

// set_ps (007de7b0) and set_vs (007de800): bind a shader on the context's constant engine when it differs
// from the one the device last bound.
D1_GAME_ABI void set_ps(GfxDevice* device, const void* ps);
D1_GAME_ABI void set_vs(GfxDevice* device, const VsWrapper* vs);

// The draws (each sets the primitive type through the table at 015d13c0, wraps the draw in the constant
// engine's pre- and post-draw, and draws nothing while the device's draw flag, +0x26, is clear):
// draw_indexed (007e15d0): count indices from the bound index buffer, from first_index.
D1_GAME_ABI void draw_indexed(GfxDevice* device, uint32_t prim, uint64_t unused, int32_t first_index, uint32_t count);
// draw_indexed_instanced (007e16a0): the same, instances times.
D1_GAME_ABI void draw_indexed_instanced(GfxDevice* device, uint32_t prim, uint32_t count, uint64_t unused,
                                        uint32_t instances, uint64_t unused2, int32_t first_index);
// draw_instanced (007e1710) and draw (007e17c0): count vertices, no index buffer.
D1_GAME_ABI void draw_instanced(GfxDevice* device, uint32_t prim, uint32_t count, uint64_t unused, uint32_t instances);
D1_GAME_ABI void draw(GfxDevice* device, uint32_t prim, uint32_t count);
// draw_quads (007e1840): prims primitives through the shared quad index list from index first (no draw-flag
// test).
D1_GAME_ABI void draw_quads(GfxDevice* device, uint32_t prim, uint32_t first, int32_t prims);
// draw_inline (007e1960): prims primitives from vertices the caller passes (stride bytes each), copied into
// the command buffer and bound as vertex buffers by the device's inline layout.
D1_GAME_ABI void draw_inline(GfxDevice* device, uint32_t prim, int32_t prims, const void* data, int32_t stride);

// device_submit_queued (007dd060): submit every ready list in the submit ring, in order; a list closed
// for a flip is submitted with the flip, after the flip timing samples are measured.
D1_GAME_ABI bool device_submit_queued(GfxDevice* device);

}  // namespace d1::engine::gfx
