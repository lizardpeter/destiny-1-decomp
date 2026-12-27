// The device contexts' command lists: begun, inherited, closed, and the calls that are not draws.
#include "device.h"

namespace d1 {

namespace nd {
static int ctx_of_dev(uint64_t dev);
uint64_t dev_addr(int i) { return g_devs[i].load(std::memory_order_acquire); }
int index_of(nb::ContextState& cx, uint64_t dev) { return cx.index >= 0 ? cx.index : cx.index = ctx_of_dev(dev); }  // (the same, kept)

static int ctx_of_dev(uint64_t dev) {
    if (!dev) return -1;
    const int n = g_ndevs.load(std::memory_order_acquire);
    for (int i = 0; i < n; ++i)
        if (g_devs[i].load(std::memory_order_relaxed) == dev) return i;
    std::lock_guard lk(g_devs_m);
    const int m = g_ndevs.load(std::memory_order_relaxed);
    for (int i = n; i < m; ++i)
        if (g_devs[i].load(std::memory_order_relaxed) == dev) return i;
    if (m >= kMaxCtx) return -1;
    g_devs[m].store(dev, std::memory_order_relaxed);
    g_ndevs.store(m + 1, std::memory_order_release);
    log("nd: device context %d at %#llx", m, (unsigned long long)dev);
    return m;
}

int ctx_of_cb(uint64_t cb) {
    const int n = g_ndevs.load(std::memory_order_acquire);
    for (int i = 0; i < n; ++i) {
        const uint64_t d = g_devs[i].load(std::memory_order_relaxed);
        if (cb == d + 0x60 || cb == d + 0xEC0) return i;
    }
    return -1;
}

List* list_of(int c) {
    if (c < 0) return nullptr;
    List* l = g_ctx[c].cur.load(std::memory_order_relaxed);
    if (!l) {
        l = new List;
        l->dev = dev_addr(c), l->made = gpu_flip_count();
        g_ctx[c].cur.store(l, std::memory_order_relaxed);
    }
    return l;
}

void clear_current(uint64_t dev, List* list) {
    const int c = ctx_of_dev(dev);
    if (c >= 0) g_ctx[c].cur.compare_exchange_strong(list, nullptr);
}

// The recording of context c's open list (null: none open), begun at its first item. It takes its submission slot
// here, before anything is looked up for it: what a list names is kept from being freed from then on, and a texture or
// buffer replaced between the look-up and the slot was freed under the GPU (60 times in one load of Earth patrol, a
// crash in one of nine).
ng::ListRecording* recording(int c) {
    List* l = list_of(c);
    if (!l) return nullptr;
    if (!l->rec) l->rec = ng::recording_new(), ng::recording_open(l->rec);
    return l->rec;
}

D1_SYSV void h_save_state(uint64_t out, uint64_t dev, uint32_t kind) {
    o_save_state(out, dev, kind);
    std::array<ng::Bound::Cb, ng::kStages * 16> a{};
    std::memcpy(a.data(), nb::context(dev).bound.cb, sizeof a);  // (the bindings the context's draws read now)
    std::lock_guard lk(g_snap_cb_m);
    g_snap_cb[out] = a;
}

D1_SYSV void h_record_segment(uint64_t record,uint64_t context,uint32_t kind,uint32_t hint,uint32_t final_flag){
    if(!ng::record_segment(reinterpret_cast<void*>(record),reinterpret_cast<const void*>(context),kind,hint,final_flag)){
        log("nd: native command segment ledger exhausted");std::abort();
    }
}

void finish(List* l) {
    if (!l->rec && !l->items.empty()) {
        // A list of memory writes only: it still needs its submission slot.
        l->rec = ng::recording_new();
        ng::recording_open(l->rec);
    }
    if (!l->rec) return;
    l->recorded = ng::recording_end(l->rec, l->handle);
    l->rec = nullptr;
}

void ctx_eop_label(uint64_t cb, uint64_t addr, uint32_t data_sel, uint64_t data, bool int_sel) {
    List* l = list_of(ctx_of_cb(cb));
    if (!l) return;
    if (addr >= 0x10000 && (data_sel == 1 || data_sel == 2 || data_sel == 3)) {
        Item it;
        it.dst = addr, it.timestamp = data_sel == 3;
        it.data.resize(data_sel == 1 ? 4 : 8);
        std::memcpy(it.data.data(), &data, it.data.size());
        l->items.push_back(std::move(it));
    }
    if (int_sel) l->eop = true;
}

void free_list(List* l) {
    if (l->rec) ng::recording_abort(l->rec), l->rec = nullptr;
    retire_chunks(std::move(l->chunks));
    delete l;
}

}  // namespace nd
using namespace nd;

ng::ListRecording* nd_recording(nb::ContextState& cx, uint64_t dev) { return g_on ? recording(index_of(cx, dev)) : nullptr; }
void device_list_begin(uint64_t dev) {
    const int c = ctx_of_dev(dev);
    if (c < 0) return;
    if (List* old = g_ctx[c].cur.exchange(nullptr)) g_records.abandon(old);
    auto* l = new List;
    l->dev = dev, l->made = gpu_flip_count();
    std::memcpy(nb::context(dev).bound.cb, g_ctx_cb[c], sizeof g_ctx_cb[c]);  // (the context's bindings)
    g_ctx[c].cur.store(l, std::memory_order_relaxed);
}

void device_list_inherit(uint64_t dev, uint64_t saved) {
    if (const int c = ctx_of_dev(dev); c >= 0)
        if (g_ctx[c].cur.load()) {
            std::lock_guard lk(g_snap_cb_m);
            if (auto it = g_snap_cb.find(saved); it != g_snap_cb.end())
                for (int st = 0; st < ng::kStages; ++st)
                    for (int sl = 0; sl < 16; ++sl)
                        if (const ng::Bound::Cb& cb = it->second[st * 16 + sl]; cb.addr) nb::context(dev).bound.cb[st][sl] = cb;
        }
}

void device_list_close(uint64_t dev, uint64_t rec) {
    const int c = ctx_of_dev(dev);
    if (c < 0 || !rec) {
        log("nd: invalid native close context");
        std::abort();
    }
    List* list = list_of(c);
    const uint64_t t0 = mono_ns();
    finish(list);
    g_close_ns += mono_ns() - t0;
    // All close-time events are captured now (the end label included). Attached before the record is
    // marked ready, so the submit always finds it.
    if (!g_records.publish(rec, list)) {
        log("nd: native close record reused before submission (%#llx)", (unsigned long long)rec);
        std::abort();
    }
    clear_current(dev, list);
    std::memcpy(nb::context(dev).bound.cb, g_ctx_cb[c], sizeof g_ctx_cb[c]);  // (an inherited view's bindings end with its list)
}

// A target binding: a new engine pass, and the list's targets from here.
void device_list_new_pass(uint64_t dev) {
    const int c = ctx_of_dev(dev);
    if (c < 0) return;
    if (ng::ListRecording* r = recording(c)) {
        const ng::Bound& d = nb::context(dev).bound;  // (its targets as the setters named them: device_list_targets)
        ng::recording_targets(r, d.color_ref, d.depth_ref);
    }
}

void device_list_targets(uint64_t device, const uint32_t* records, uint32_t depth) {
    const int c = ctx_of_dev(device);
    nb::set_device_targets(c, records, depth);
    ng::Bound& d = nb::context(device).bound;  // (the targets the context's draws and clears render to)
    for (int i = 0; i < 4; ++i) d.color_ref[i] = nb::device_colour(c, i);
    d.depth_ref = nb::device_depth(c), d.color_ref[4] = ~0u;
}
uint32_t device_list_depth(uint64_t device) { return nb::device_depth(ctx_of_dev(device)); }

void native_gpu_sync(uint64_t device) {
    const int c = ctx_of_dev(device);
    if (c < 0) return;
    ng::recording_sync(recording(c), nullptr, 0);  // (everything)
}

void native_gpu_flush_targets(uint64_t device, const void* const* colour, const uint32_t* records, int n, uint32_t depth) {
    const int c = ctx_of_dev(device);
    if (c < 0) return;
    uint32_t refs[5] = {~0u, ~0u, ~0u, ~0u, nb::fill_ref_of(depth)};
    uint8_t mask = refs[4] != nb::kNoFill ? 0x10 : 0;
    for (int i = 0; i < n && i < 4; ++i)
        if (colour[i]) refs[i] = records ? nb::fill_ref_of(records[i]) : ~0u, mask |= uint8_t(1u << i);
    if (mask) ng::recording_sync(recording(c), refs, mask);
}
void native_end_of_pipe_interrupt(uint64_t device) {
    if (List* l = list_of(ctx_of_cb(field<uint64_t>(device, 0x50)))) l->eop = true;
}
void native_occlusion_counters(uint64_t device, bool end, uint64_t* counters) {
    const int c = ctx_of_cb(field<uint64_t>(device, 0x50));
    if (c >= 0 && uint64_t(counters) >= 0x10000) ng::recording_zpass(recording(c), uint64_t(counters) + (end ? 8 : 0));
}
static void predicate(uint64_t device, uint64_t counters, bool visible) {  // (0: no more)
    const uint64_t cb = field<uint64_t>(device, 0x50);
    uint8_t& flags = *reinterpret_cast<uint8_t*>(cb + 0x28);
    flags = uint8_t(counters ? flags | 1 : flags & ~1);
    if (const int c = ctx_of_cb(cb); c >= 0) ng::recording_predicate(recording(c), counters & ~15ull, visible);
}
void native_predicate_begin(uint64_t device, const uint64_t* counters, bool visible) { predicate(device, uint64_t(counters), visible); }
void native_predicate_end(uint64_t device) { predicate(device, 0, false); }

void native_render_target_copy(uint64_t device, uint32_t src, uint32_t dst) {
    if (const int c = ctx_of_dev(device); c >= 0) ng::recording_copy(recording(c), src, dst, nullptr);
}

void native_render_target_read_back(uint64_t device, uint32_t src, uint64_t memory, uint32_t pitch) {
    if (const int c = ctx_of_dev(device); c >= 0 && memory) ng::recording_read_back(recording(c), src, memory, pitch);
}

// 0x7E05C0 compute_copy(D, source RT, sx, sy, w, h, destination RT, dx, dy): the engine's copy of
// a region of one render target into another (constant buffer {dx, dy, sx, sy, w, h} for the copy
// shader at G+0x68, dispatched in 8x8 groups). Recorded natively as an image copy between the two
// targets' own images, in order with the context's draws.
void native_compute_copy(uint64_t device, uint32_t src, int32_t sx, int32_t sy, int32_t w, int32_t h, uint32_t dst, int32_t dx, int32_t dy) {
    const int c = ctx_of_dev(device);
    if (c < 0 || !w || !h) return;
    const uint32_t r[6] = {uint32_t(sx), uint32_t(sy), uint32_t(w), uint32_t(h), uint32_t(dx), uint32_t(dy)};
    ng::recording_copy(recording(c), src, dst, r);
}

}  // namespace d1
