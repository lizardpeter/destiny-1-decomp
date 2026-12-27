// The engine's GPU device, natively: what its device layer (eboot 007d8000-007e4000, enhanced/.../engine/gfx/) calls
// (../device_lists.h), on the renderer (gfx/render_api.h). Shared by the files here.
//
// Each engine context records on its own thread: its setters keep their state in nb::ContextState, a draw works out
// what they changed (draws.cpp) and records it into the context's list (lists.cpp). Closed lists go to the GPU in the
// engine's order (submission.cpp). See docs/native-device-layer.md.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../device_lists.h"
#include "../frame_telemetry.h"
#include "../frontend.h"
#include "../host_memory.h"
#include "../native_fixed_render_state.h"
#include "../native_record_registry.h"
#include "../native_submission.h"
#include "../os.h"
#include "../package_scan.h"
#include "../port.h"
#include "../runtime.h"
#include "../settings.h"
#include "assets/tiling.h"
#include "backend/buffer_binding.h"
#include "backend/camera_latch.h"
#include "backend/command_memory_contract.h"
#include "backend/command_memory_pool.h"
#include "backend/context.h"
#include "backend/displays.h"
#include "backend/list_close_contract.h"
#include "backend/low_latency.h"
#include "backend/render_targets.h"
#include "backend/resource_gate.h"
#include "backend/resource_objects.h"
#include "backend/vertex_layouts.h"
#include "backend/window_wish.h"
#include "engine/gfx/device_context.h"
#include "formats.h"
#include "render_api.h"

namespace d1 {
void* hook_eboot_function(uint64_t off, const void* host);  // hooks.cpp
bool replace_eboot_function(uint64_t off, const void* host);  // hooks.cpp
uint64_t gpu_flip_count();                                  // presenter.cpp
uint64_t gpu_queue_wait_ns();                               // presenter.cpp

template <class T>
T field(uint64_t dev, uint64_t off) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(dev + off), sizeof v);
    return v;
}

namespace nr {
inline uint64_t g_base = 0;  // eboot base

template <class T>
T eb(uint64_t off) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(g_base + off), sizeof v);
    return v;
}
inline int g_dump_every = 0;       // write every Nth executed frame (0: none)
inline uint64_t g_executed_frames = 0;
inline bool g_frame_executed = false;
inline uint64_t g_exec_ns = 0, g_flip_ns = 0;

}  // namespace nr

template <class Fn>
bool hook(uint64_t off, Fn host, Fn& orig, const char* name) {
    void* t = hook_eboot_function(off, reinterpret_cast<const void*>(host));
    if (!t) {
        log("native gfx: hooking %s (eboot+%#llx) failed", name, (unsigned long long)off);
        return false;
    }
    orig = reinterpret_cast<Fn>(t);
    return true;
}

namespace resev {

// Both switch dispatchers and their leaves define AL, not full RAX.
// The retail high-mip bind at CBAA4 is followed immediately by E01E0.
// Keep the publication gate across that pair, not across unrelated calls.
inline thread_local decltype(ng::resource_gate().change()) pending_mip_bind;
inline thread_local bool t_mips_pair=false;  // inside tag_resource_event's high-mip bind and mip apply (P0071)

// The publication gate held across a buffer leaf's field writes and its native buffer (P0073).
inline thread_local decltype(ng::resource_gate().change()) t_publish;

}  // namespace resev

namespace nd {
inline bool g_on = false;

// An end-of-pipe label of the list (data -> dst, written when the GPU completes the submission).
struct Item {
    bool timestamp = false;
    uint64_t dst = 0, mapping = 0;
    std::vector<uint8_t> data;
};

// Constant buffers bound on each device context: they stay bound across its command lists (the
// console keeps them in constant-engine RAM between command buffers), so a list starts with them.
inline ng::Bound::Cb g_ctx_cb[16][ng::kStages][16] = {};

struct List {
    uint64_t dev = 0;
    std::vector<Item> items;
    std::vector<uint8_t*> chunks;
    size_t used = 0;
    bool eop = false;
    uint64_t made = 0;
    bool recorded = false;
    uint32_t handle = 0;
    // Recorded as the engine builds it: every draw, clear, copy, sync point and query is recorded on
    // the list's command buffer at its call (a self-contained draw into the open pass without the lock,
    // anything else under it). `items` keeps only what the list's submission does (memory copies, data
    // writes, end-of-pipe labels).
    ng::ListRecording* rec = nullptr;
};

// 0x7DD060 submits record+0x30 directly. The registry transfers the native
// list once for each record use.
inline NativeRecordRegistry<List> g_records;
constexpr int kMaxCtx = 16;
inline std::atomic<uint64_t> g_devs[kMaxCtx];
inline std::atomic<int> g_ndevs{0};
inline std::mutex g_devs_m;

struct alignas(64) Ctx { std::atomic<List*> cur{nullptr}; };  // (each its own thread's cache line)
inline Ctx g_ctx[kMaxCtx];
inline std::atomic<uint64_t> g_draw_call_ns{0}, g_draw_calls{0}, g_close_ns{0};  // (statistics: see DrawCallTimer)

inline uint64_t mono_ns() {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

// A render view's state snapshot (0x7DB900 saves the main context's state into the view at +0xC18
// as its list ends; worker lists restore it through cmdlist_begin_inherit). The constant buffers
// bound on the saving context at that moment belong to the snapshot: the view's screen constants
// (slot 13, written per view by 0x81FB90 / 0x820330 / 0x820480) are bound there and read by the
// worker lists. A worker list starts with them bound, so its draws need no binding decided at
// submission (docs/native-port-plan.md).
using SaveStateFn = D1_SYSV void (*)(uint64_t, uint64_t, uint32_t);
inline SaveStateFn o_save_state;
inline std::mutex g_snap_cb_m;
inline std::unordered_map<uint64_t, std::array<ng::Bound::Cb, ng::kStages * 16>> g_snap_cb;

template<class T> void put_field(uint64_t base,uint64_t offset,T value) {
    std::memcpy(reinterpret_cast<void*>(base+offset),&value,sizeof value);
}
inline std::unique_ptr<ng::cbm::Pool> g_cbm_pool;
inline std::array<uint32_t,ng::cbm::slot_count*2> g_cbm_table{};
inline uint64_t g_cbm_base=0,g_cbm_manager=0;

// The command-buffer arena: the memory the device contexts allocate constants from (s_alloc). As on
// the console, the GPU reads it in place: the renderer imports it (ng::constant_memory,
// VK_EXT_external_memory_host) and every draw binds the range the engine bound, so the GPU sees the
// game's own writes, including writes made after the draw call. Allocations are aligned to the GPU's
// uniform-buffer offset alignment (ng::constant_alignment).
constexpr uint64_t kArenaChunk = ng::kConstChunk, kArenaReserve = 256ull << 20;  // (peak use measured 36 MiB)
inline uint64_t g_arena_size = 0;  // the part the GPU imported (chunks are handed out only from it)
inline std::mutex g_arena_m;
inline uint8_t* g_arena = nullptr;
inline std::vector<uint32_t> g_arena_free;
inline std::mutex g_global_alloc_m;
inline std::vector<uint8_t*> g_global_alloc;

// A list's chunks are reused once the GPU has finished every recording made up to the list's
// release (the GPU reads constants from them directly). A chunk that holds a binding that stays
// bound (a context's, or a render view snapshot's) can be read by later lists: it waits, and its
// release serial moves to the latest recording.
inline std::mutex g_retired_m;
inline std::deque<std::pair<uint64_t, std::vector<uint8_t*>>> g_retired;

}  // namespace nd
void gnm_signal_eop();  // presenter.cpp

// The queue owns detached native lists, not pointers into the engine's
// reusable console-shaped command buffers. The retail record address is the boundary key.
struct NativeSubmission {
    std::vector<nd::List*> lists;
};

// Engine-thread time spent in the draw calls (statistics): one call in 64 timed, for all of them (reading the clock and
// a counter every thread writes would cost more than the rest of the call).
struct DrawCallTimer {
    static constexpr uint32_t kTimed = 64;
    static inline thread_local uint32_t calls = 0;
    const uint64_t t0 = calls++ % kTimed ? 0 : nd::mono_ns();
    ~DrawCallTimer() {
        if (t0) nd::g_draw_call_ns += (nd::mono_ns() - t0) * kTimed, nd::g_draw_calls += kTimed;
    }
};

// The functions the files share.
void draw(uint64_t dev, uint8_t prim, const ng::DrawCall& call);
ng::ListRecording* nd_recording(nb::ContextState& cx, uint64_t dev);

namespace nd {
uint64_t dev_addr(int i);
int index_of(nb::ContextState& cx, uint64_t dev);
int ctx_of_cb(uint64_t cb);
List* list_of(int c);
void clear_current(uint64_t dev, List* list);
ng::ListRecording* recording(int c);
D1_SYSV void h_save_state(uint64_t out, uint64_t dev, uint32_t kind);
D1_SYSV void h_cbm_init(uint64_t cbm,uint32_t bytes);
D1_SYSV bool h_cbm_retire(uint64_t cbm);
D1_SYSV void h_cbm_wait(uint64_t cbm);
D1_SYSV void h_cbm_reclaim(uint64_t cbm);
D1_SYSV uint64_t h_cbm_reserve(uint64_t cbm);
D1_SYSV uint64_t h_cbm_chunk(uint64_t cbm,uint32_t bytes,uint32_t alignment,uint64_t rec);
D1_SYSV void h_cbm_close(uint64_t cbm,uint32_t emit,uint32_t index,uint64_t rec,uint64_t gfx);
D1_SYSV void h_cbm_tick(uint64_t cbm);
D1_SYSV uint32_t h_cbm_block_size(uint64_t cbm);
D1_SYSV void h_cbm_destroy(uint64_t cbm);
D1_SYSV void h_record_segment(uint64_t record,uint64_t context,uint32_t kind,uint32_t hint,uint32_t final_flag);
void finish(List* l);
bool arena_init();
void ctx_eop_label(uint64_t cb, uint64_t addr, uint32_t data_sel, uint64_t data, bool int_sel);
void retire_chunks(std::vector<uint8_t*>&& cs);
void free_list(List* l);

}  // namespace nd

namespace nr {
int gnm_stage_index(uint32_t gnm_stage);

}  // namespace nr

}  // namespace d1
